//! Only compiled into isolated benchmarks. Measure wall clock on the render thread.
use std::{sync::atomic::{AtomicBool, AtomicUsize, Ordering::Relaxed},
          thread, time::{Duration, Instant}};

// Calibrate on the current EGL context, before loading any guest code.
pub(crate) fn calibrate() -> String {
    extern "C" {
        fn bridge_error() -> *const std::ffi::c_char;
        fn glGetError() -> u32;
    }
    let start=Instant::now();
    for _ in 0..512 {std::hint::black_box(Instant::now());}
    let clock=Instant::now();
    for _ in 0..512 {std::hint::black_box(unsafe {bridge_error()});}
    let state=Instant::now();
    let mut error=0;
    for _ in 0..512 {error |= unsafe {glGetError()};}
    let end=Instant::now();
    let us=|t:Duration| t.as_secs_f64()*1e6/512.0;
    format!("calibrate us clock={:.3} bridge_tls={:.3} glGetError={:.3} error={error:x}",
            us(clock-start), us(state-clock), us(end-state))
}

// One renderer per benchmark process. Reading the emulator clock on every
// import badly distorts execution, so sample the current category off-thread.
const IDLE: usize = 0;
const GUEST: usize = 1;
const GL: usize = 2;
const HOST: usize = 3;
const DRAW: usize = 4;
const QUERY: usize = 5;
const CHECK: usize = 6;
static PHASE: AtomicUsize = AtomicUsize::new(IDLE);
static RUNNING: AtomicBool = AtomicBool::new(false);
static HITS: [AtomicUsize;7] = [const { AtomicUsize::new(0) };7];
static CHECKS: AtomicUsize = AtomicUsize::new(0);
static GL_COUNTS: [AtomicUsize;crate::hle::gl::GL_FUNCS.len()] =
    [const { AtomicUsize::new(0) };crate::hle::gl::GL_FUNCS.len()];

pub(crate) fn count_gl(id:u32) {
    if PHASE.load(Relaxed)!=IDLE {
        if let Some(v)=GL_COUNTS.get(id as usize) {v.fetch_add(1,Relaxed);}
    }
}

#[no_mangle]
extern "C" fn sand_check_begin()->usize {
    let previous=PHASE.load(Relaxed);
    if previous!=IDLE {
        CHECKS.fetch_add(1,Relaxed);
        PHASE.store(CHECK,Relaxed);
    }
    previous
}

#[no_mangle]
extern "C" fn sand_check_end(previous:usize) {
    PHASE.store(previous,Relaxed);
}

pub(crate) struct Sampler(Option<thread::JoinHandle<()>>);

impl Sampler {
    pub fn start() -> Result<Self,String> {
        if RUNNING.swap(true, Relaxed) {return Err("sampler already active".into());}
        Self::reset();
        let worker=thread::Builder::new().name("Sand-sample".into()).spawn(|| {
            let mut seed=17u32;
            while RUNNING.load(Relaxed) {
                seed=seed.wrapping_mul(1664525).wrapping_add(1013904223);
                thread::sleep(Duration::from_micros(450+(seed>>23) as u64));
                let phase=PHASE.load(Relaxed);
                if phase!=IDLE {HITS[phase].fetch_add(1,Relaxed);}
            }
        }).map_err(|e|{RUNNING.store(false,Relaxed); e.to_string()})?;
        Ok(Self(Some(worker)))
    }
    pub fn reset() {
        #[cfg(art_jit)]
        IMPORTS.with(|slots|slots.borrow_mut().fill(0));
        for counter in HITS.iter().chain(&GL_COUNTS) {counter.store(0,Relaxed);}
        CHECKS.store(0,Relaxed);
    }
    pub fn begin(&self) {PHASE.store(GUEST, Relaxed);}
    pub fn end(&self) {PHASE.store(IDLE, Relaxed);}
}
impl Drop for Sampler {
    fn drop(&mut self) {
        self.end();
        RUNNING.store(false, Relaxed);
        if let Some(worker)=self.0.take() {let _=worker.join();}
    }
}

#[cfg(art_jit)]
thread_local! {
    // The A32 import table spans 0x10000..0x1f000 at four bytes per slot.
    static IMPORTS:std::cell::RefCell<[u32;0x3c00]>=const {std::cell::RefCell::new([0;0x3c00])};
}

#[cfg(art_jit)]
pub(crate) fn imports(emu:&crate::Emu)->String {
    IMPORTS.with(|slots|{
        let mut counts=slots.borrow_mut();
        let mut used:Vec<_>=counts.iter().copied().enumerate().filter(|&(_,n)|n>0).collect();
        counts.fill(0);
        used.sort_unstable_by_key(|&(_,n)|std::cmp::Reverse(n));
        let total=used.iter().map(|&(_,n)|u64::from(n)).sum::<u64>();
        let top=used.iter().take(6).map(|&(id,n)|format!("{}:{n}",emu.hle.thunk_name(id as u32))).collect::<Vec<_>>();
        format!("window_imports={total} top_imports={}",top.join(","))
    })
}

pub(crate) fn dispatch(emu: &mut crate::Emu, id: u32) -> crate::hle::Flow {
    let prior=PHASE.load(Relaxed);
    if prior==IDLE {return crate::hle::dispatch(emu,id);}
    #[cfg(art_jit)]
    IMPORTS.with(|slots|{if let Some(n)=slots.borrow_mut().get_mut(id as usize){*n+=1;}});
    let name=emu.hle.thunk_name(id).as_bytes();
    let is_gl=name.starts_with(b"gl") && name.get(2).is_some_and(u8::is_ascii_uppercase);
    let phase=if !is_gl {HOST}
        else if matches!(name,b"glDrawArrays"|b"glDrawElements") {DRAW}
        else if name.starts_with(b"glGet") || name.starts_with(b"glIs") {QUERY}
        else {GL};
    PHASE.store(phase,Relaxed);
    let result = crate::hle::dispatch(emu, id);
    PHASE.store(prior,Relaxed);
    result
}

#[derive(Default)]
pub(crate) struct Window {
    samples: u32,
    ops: u64,
    gl_calls: u64,
    total: Duration,
    render: Duration,
    present: Duration,
    wait: Duration,
}

impl Window {
    pub fn record(&mut self, frame: usize, before: (u64,u64), after: (u64,u64),
                  times: [Instant; 5]) -> Option<String> {
        let [start, rendered, swap, presented, done] = times;
        self.samples += 1;
        self.ops += after.0 - before.0;
        self.gl_calls += after.1 - before.1;
        self.total += done - start;
        self.render += rendered - start;
        self.present += presented - swap;
        self.wait += done - presented;
        if self.samples < 48 { return None; }
        let ms = |d: Duration| d.as_secs_f64() * 1000.0 / self.samples as f64;
        let hits=HITS.each_ref().map(|v| v.swap(0,Relaxed));
        let count=hits.iter().sum::<usize>();
        let estimate=|phase:usize| ms(self.render) * hits[phase] as f64 / count.max(1) as f64;
        let gl=estimate(GL)+estimate(DRAW)+estimate(QUERY)+estimate(CHECK);
        let checks=CHECKS.swap(0,Relaxed) as f64 / self.samples as f64;
        let mut calls:Vec<_>=GL_COUNTS.iter().enumerate()
            .map(|(idx,c)|(c.swap(0,Relaxed),crate::hle::gl::GL_FUNCS[idx]))
            .filter(|(n,_)|*n>0).collect();
        calls.sort_unstable_by(|a,b|b.cmp(a));
        let top=calls.iter().take(48).map(|(n,k)|format!("{k}={:.1}",*n as f64/self.samples as f64))
            .collect::<Vec<_>>().join(" ");
        let message = format!(
            "timing end={} n={} ops={} glcalls={} hits={} mean_ms={:.3} guest_est={:.3} gl_est={gl:.3} hle_est={:.3} swap={:.3} wait={:.3} extra={:.3} checks={checks:.1} check_est={:.3} draw_est={:.3} query_est={:.3} state_est={:.3} {top}",
            frame, self.samples, self.ops / self.samples as u64, self.gl_calls / self.samples as u64,
            count, ms(self.total), estimate(GUEST), estimate(HOST), ms(self.present), ms(self.wait),
            ms(self.total - self.render - self.present - self.wait),
            estimate(CHECK),estimate(DRAW),estimate(QUERY),estimate(GL));
        *self = Self::default();
        Some(message)
    }
}
