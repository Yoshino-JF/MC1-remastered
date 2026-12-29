use crate::{bundle::Linked, direct::Roots, hle::gl::GL_FUNCS, mem::Memory, platform::{Platform,JValue}};
use std::{collections::{HashMap,HashSet},ffi::{CString,c_void,c_char},time::Instant};
#[cfg(art_jit)]
use std::sync::atomic::{AtomicU64,Ordering};
#[cfg(art_jit)]
static BLOCKS:AtomicU64=AtomicU64::new(0);
// Report translated blocks only. Never persist guest code or translation state.
#[cfg(art_jit)]
#[no_mangle]
pub extern "C" fn rd_block_seen(_offset:u64) {
    BLOCKS.fetch_add(1,Ordering::Relaxed);
    #[cfg(sand_60)]
    USED.store(_offset,Ordering::Relaxed);
}
#[cfg(sand_60)]
static USED:AtomicU64=AtomicU64::new(0);
#[cfg(sand_60)]
thread_local! { static GL_NS:std::cell::Cell<Option<u64>>=const {std::cell::Cell::new(None)}; }

#[cfg(all(art_jit,target_arch="x86_64"))]
mod cache {
    use std::cell::Cell;
    // One renderer owns the JIT. Count only actual emissions, never block lookups.
    thread_local! {static STATS:Cell<(usize,usize,u64,u64)>=const {Cell::new((0,0,0,0))};}
    #[no_mangle]
    pub extern "C" fn sand_cache_event(capacity:usize,remaining:usize,cleared:bool) {
        STATS.with(|s|{
            let (_,_,blocks,flushes)=s.get();
            s.set((capacity,capacity.saturating_sub(remaining),blocks+u64::from(!cleared),flushes+u64::from(cleared)));
        });
    }
    pub fn reset() {STATS.with(|s|s.set((0,0,0,0)));}
    #[cfg(sand_60)]
    pub fn used()->u64 {STATS.with(|s|s.get().1 as u64)}
    pub fn report()->String {
        let (size,used,blocks,flushes)=STATS.with(Cell::get);
        format!("jit_cache={size} jit_used={used} jit_blocks={blocks} jit_flushes={flushes}")
    }
}

extern "C" {
    #[cfg(sand_60)]
    fn engine_next(ctx:*mut c_void)->i32;
    #[cfg(sand_60)]
    fn engine_report(ctx:*mut c_void,line:*const c_char);
    #[cfg(sand_60)]
    fn sand_filtered(enable:bool)->u32;
    #[cfg(any(target_arch="x86_64",sand_60))]
    fn sand_check_mode(mode:u32);
    fn sand_gl(name:*const u8,len:usize,base:*mut u8,size:usize,args:*const u32) -> u32;
    fn engine_log(text:*const c_char);
    fn engine_read(ctx:*mut c_void,key:*const c_char,sink:*mut c_void,
                   copy:unsafe extern "C" fn(*mut c_void,*const u8,usize))->i32;
    fn engine_variation()->u32;
    fn engine_poll(ctx:*mut c_void)->i32;
    fn engine_present(ctx:*mut c_void)->i32;
    fn engine_sound(ctx:*mut c_void,op:i32,id:i32,name:*const c_char,volume:f32,rate:f32)->i32;
}

fn note(msg:&str) {
    if let Ok(c)=CString::new(msg) {unsafe {engine_log(c.as_ptr())}}
}

unsafe extern "C" fn copy_asset(sink:*mut c_void,bytes:*const u8,n:usize) {
    (*sink.cast::<Vec<u8>>()).extend_from_slice(std::slice::from_raw_parts(bytes,n));
}

struct Host {
    ctx:*mut c_void,
    assets:HashMap<String,Vec<u8>>,
    callbacks:HashSet<String>,
    start:Instant,
    logs:usize,
    saves:crate::storage::SandProfile,
    _writer:std::fs::File,
    save_fault:bool,
}
impl Platform for Host {
    fn log(&mut self,msg:&str) {
        if msg.starts_with("I/Xplayer:") {return;}
        if self.logs<60 {note(&msg.chars().take(180).collect::<String>());}
        self.logs+=1;
    }
    fn now_ms(&mut self)->f64 {self.start.elapsed().as_secs_f64()*1000.}
    fn wall_time(&mut self)->f64 {std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_secs_f64()}
    fn file_size(&mut self,key:&str)->Option<u64> {
        if let Some(bytes)=self.assets.get(key) {return Some(bytes.len() as u64);}
        if !key.is_ascii() || key.len()>256 {return None;}
        let path=CString::new(key).ok()?;
        let mut data=Vec::new();
        let n=unsafe {engine_read(self.ctx,path.as_ptr(),(&mut data as *mut Vec<u8>).cast(),copy_asset)};
        if self.assets.len()<22 || n<0 {self.log(&format!("asset {key} bytes={n}"));}
        if n<0 {return None;}
        self.assets.insert(key.into(),data);
        Some(n as u64)
    }
    fn file_read(&mut self,key:&str,offset:u64,dst:&mut [u8])->usize {
        let Some(data)=self.assets.get(key).and_then(|b|b.get(offset as usize..)) else {return 0;};
        let n=data.len().min(dst.len());
        dst[..n].copy_from_slice(&data[..n]);
        n
    }
    fn save_load(&mut self,key:&str)->Option<Vec<u8>> {
        if !crate::storage::valid_save_key(key) {return None;}
        let data=self.saves.load(key)?;
        if self.saves.loads<=16 {note(&format!("save load {key} bytes={}",data.len()));}
        Some(data)
    }
    fn save_store(&mut self,key:&str,data:&[u8]) {
        if !crate::storage::valid_save_key(key) {self.save_fault=true;return;}
        self.saves.store(key,data);
        if self.saves.writes<8 {note(&format!("save store {key} bytes={}",data.len()));}
    }
    fn save_delete(&mut self,key:&str) {
        if crate::storage::valid_save_key(key) {self.saves.delete(key);}
    }
    fn checkpoint(&mut self)->Result<(),String> {
        if self.save_fault {return Err("invalid save key".into());}
        let before=self.saves.writes;
        self.saves.flush().map_err(|e|format!("save flush: {e}"))?;
        if self.saves.writes!=before {note(&format!("save committed writes={}",self.saves.writes));}
        Ok(())
    }
    fn java_call(&mut self,class:&str,name:&str,sig:&str,args:&[JValue])->JValue {
        if class=="com/gameloft/android/GAND/GloftMCHP/GLMediaPlayer" {
            use JValue::{Int,Str,Float};
            let cmd=match (name,args) {
                ("registerSoundFile",[Int(id),Str(Some(key))]) if key.is_ascii() =>
                    Some((1,*id,CString::new(key.as_str()).ok(),0.,0.)),
                ("loadSound",[Int(id)])=>Some((2,*id,None,0.,0.)),
                ("playSound",[Int(id),Float(volume),Float(rate)])=>Some((3,*id,None,*volume,*rate)),
                ("stopSound",[Int(id)])=>Some((4,*id,None,0.,0.)),
                ("stopAllSounds",[])=>Some((5,-1,None,0.,0.)),
                ("stopAllSFX",[])=>Some((5,0,None,0.,0.)),
                ("destroySoundPool",[])=>Some((6,-1,None,0.,0.)),
                ("releaseSoundPool",[])=>Some((6,0,None,0.,0.)),
                ("initSoundPoolArray",[])=>Some((7,0,None,0.,0.)),
                ("isSoundLoaded",[Int(id),_])=>Some((8,*id,None,0.,0.)),
                ("unloadSound",[Int(id),_])=>Some((9,*id,None,0.,0.)),
                ("pauseAllSound",[])=>Some((10,0,None,0.,0.)),
                ("resumeAllSound",[])=>Some((11,0,None,0.,0.)),
                ("playMusic",[Int(id),Float(volume),Int(repeat)])=>
                    Some((12,*id,None,*volume,if *repeat>0 {1.} else {0.})),
                ("stopMusic"|"unloadMusic",[Int(id)])=>Some((13,*id,None,0.,0.)),
                ("isMediaPlaying",[Int(id)])=>Some((14,*id,None,0.,0.)),
                ("setVolumeMusic",[Float(volume)])=>Some((15,0,None,*volume,0.)),
                ("stopAllMusic",[])=>Some((13,-1,None,0.,0.)),
                ("pauseAllMusic"|"suspend",[])=>Some((16,-1,None,0.,0.)),
                ("resumeAllMusic"|"resume",[])=>Some((17,-1,None,0.,0.)),
                ("pauseMusic",[Int(id)])=>Some((16,*id,None,0.,0.)),
                ("resumeMusic",[Int(id)])=>Some((17,*id,None,0.,0.)),
                _=>None
            };
            if let Some((op,id,key,volume,rate))=cmd {
                let ptr=key.as_ref().map_or(std::ptr::null(),|k|k.as_ptr());
                return Int(unsafe{engine_sound(self.ctx,op,id,ptr,volume,rate)});
            }
            #[cfg(sand_bench)]
            if let ("loadMovie",[Str(Some(key)),..])=(name,args) {
                note(&format!("movie requested {:?} {sig}",key.chars().take(80).collect::<String>()));
            }
        }
        let method=format!("{class}.{name}{sig}");
        if self.callbacks.len()<60 && self.callbacks.insert(method.clone()) {note(&format!("unhandled {method}"));}
        JValue::Object(0)
    }
    fn gl(&mut self,mem:&mut Memory,id:u32,args:&[u32])->u32 {
        #[cfg(sand_bench)]
        crate::timing::count_gl(id);
        let name=GL_FUNCS.get(id as usize).copied().unwrap_or("unknown");
        let mut a=[0u32;12];
        a[..args.len()].copy_from_slice(args);
        let bytes=mem.slice_mut(0,crate::mem::GUEST_SIZE);
        #[cfg(sand_60)]
        let timer=GL_NS.with(|s|s.get().map(|_|Instant::now()));
        let value=unsafe {sand_gl(name.as_ptr(),name.len(),bytes.as_mut_ptr(),bytes.len(),a.as_ptr())};
        #[cfg(sand_60)]
        if let Some(t)=timer {GL_NS.with(|s|s.set(Some(s.get().unwrap_or(0)+t.elapsed().as_nanos() as u64)));}
        value
    }
}

fn run(ctx:*mut c_void,image:&[u8],diagnostic:bool,width:u32,height:u32,save_root:&str)->Result<String,String> {
    #[cfg(sand_bench)]
    note(&crate::timing::calibrate());
    let pkg="com.gameloft.android.GAND.GloftMCHP";
    let roots=Roots::new(pkg,"/sdcard/gameloft/games/sandstorm/")?;
    #[cfg(all(art_jit,sand_bench))]
    cache::reset();
    use crate::storage::SaveSlot;
    let user=if diagnostic {SaveSlot::Diagnostic} else if cfg!(sand_bench) {SaveSlot::Benchmark} else {SaveSlot::Player}.name();
    let (saves,writer)=crate::storage::open_profile(&roots,std::path::Path::new(save_root),user)?;
    note(&format!("save profile={user} restored={} recovered={}",saves.restored,saves.recovered));
    let host=Host{ctx,assets:HashMap::new(),callbacks:HashSet::new(),start:Instant::now(),logs:0,
        saves,_writer:writer,save_fault:false};
    let jit=cfg!(art_jit) && (diagnostic || cfg!(sand_60));
    let mut rt=Linked::link(&[image])?.attach(roots,Box::new(host),jit)?;
    note(if jit {"start Dynarmic, constructors"} else {"start ARM interpreter, constructors"});
    rt.start(&["libsandstorm.so"])?;
    note(&format!("constructors complete {:?}",rt.sand_stats()));
    let mut handles=HashMap::new();
    let mut invoke=|rt:&mut crate::bundle::Runtime,class:&str,instance:bool,method:&str,args:&[u32]|->Result<u32,String>{
        let owner=format!("{}/{}",pkg.replace('.',"/"),class);
        let handle=*handles.entry((owner.clone(),instance)).or_insert_with(||rt.sand_handle(&owner,instance));
        let symbol=format!("Java_{}_{}",owner.replace('/',"_"),method);
        if method=="nativeRender" {
            rt.sand_frame();
        }
        let trace=method!="nativeRender" && !method.starts_with("nativeTouch");
        if trace {note(&format!("enter {class}.{method}"));}
        let result=rt.sand_jni(&symbol,handle,args).map_err(|e|format!("{class}.{method} {e}"))?;
        if trace {note(&format!("returned {method} {:?}",rt.sand_stats()));}
        Ok(result)
    };
    let renderer="SandstormRenderer";
    invoke(&mut rt,renderer,true,"nativeGetJNIEnv",&[])?;
    invoke(&mut rt,"GLResLoader",false,"nativeInit",&[0])?;
    let total=invoke(&mut rt,"GLMediaPlayer",false,"nativeGetTotalSounds",&[])?;
    let same=invoke(&mut rt,"GLMediaPlayer",false,"nativeGetTotalSoundsOfSameInstance",&[])?;
    note(&format!("sound limits {total} {same}"));
    invoke(&mut rt,"GLMediaPlayer",false,"nativeInit",&[])?;
    invoke(&mut rt,"Sandstorm",false,"nativeInit",&[])?;
    invoke(&mut rt,renderer,true,"nativeInit",&[0,1,width,height,0])?;
    invoke(&mut rt,renderer,false,"nativeResize",&[width,height])?;
    let mut peak=0;
    let mut frames=0;
    let start=Instant::now();
    let mut paused=false;
    let mut last_save=Instant::now();
    #[cfg(sand_bench)]
    let mut timing=crate::timing::Window::default();
    #[cfg(sand_bench)]
    let sampler=crate::timing::Sampler::start()?;
    #[cfg(sand_bench)]
    let (mut mode,mut adaptive)=(if diagnostic {0} else {2},!diagnostic);
    #[cfg(not(sand_bench))]
    let adaptive=cfg!(sand_60) || (cfg!(target_arch="x86_64") && !diagnostic);
    #[cfg(all(any(target_arch="x86_64",sand_60),not(sand_bench)))]
    let mode=if diagnostic {0} else {2};
    #[cfg(any(target_arch="x86_64",sand_60))]
    unsafe {sand_check_mode(mode);}
    #[cfg(sand_60)]
    let mut pacer=crate::pacing::Pacer::default();
    #[cfg(sand_60)]
    let mut sample=crate::pacing::Sample::new();
    #[cfg(sand_60)]
    extern "C" {fn sand_set_fast(on:bool);fn sand_take(out:*mut u64);}
    #[cfg(sand_60)]
    let mut current_fast=None;
    #[cfg(sand_60)]
    note(&format!("target_hz=60 jit={jit} checks={mode}"));
    'render: loop {
        #[cfg(sand_60)]
        let flags=unsafe{engine_next(ctx)};
        #[cfg(sand_60)]
        {
            if current_fast!=Some(flags&4!=0) {
                current_fast=Some(flags&4!=0);
                unsafe {sand_set_fast(flags&4!=0);sand_take([0u64;7].as_mut_ptr());}
                sample=crate::pacing::Sample::new();
            }
            let skipped=unsafe{sand_filtered(flags&2!=0)};
            if sample.filter!=(flags&2!=0) {
                sample=crate::pacing::Sample::new();
                sample.filter=flags&2!=0;
            } else {sample.skipped+=skipped;}
        }
        #[cfg(sand_60)]
        let frame_start=Instant::now();
        for _ in 0..64 {
            let event=unsafe {engine_poll(ctx)};
            match event {
                -1=>break 'render,
                #[cfg(sand_bench)]
                -7..=-5 if !paused=>{
                    match event {
                        -7=>adaptive=!adaptive,
                        -6=>mode=if mode==2 {1} else {2},
                        _=>mode=if mode==0 {1} else {0},
                    }
                    unsafe {sand_check_mode(mode);}
                    timing=crate::timing::Window::default();
                    crate::timing::Sampler::reset();
                    note(&format!("checks mode={mode} adaptive={adaptive}"));
                }
                #[cfg(art_jit)]
                -4 if !paused && frames>8=>{
                    rt.sand_activate_jit()?;
                    #[cfg(sand_bench)] {
                        timing=crate::timing::Window::default();
                        crate::timing::Sampler::reset();
                    }
                    note("Dynarmic active at frame boundary");
                },
                -2 | -3=>{
                    paused=event == -2;
                    #[cfg(sand_60)]
                    {sample=crate::pacing::Sample::new();}
                    invoke(&mut rt,"SandstormGLSurfaceView",true,if paused {"nativePause"} else {"nativeResume"},&[])?;
                    if paused {rt.checkpoint()?;}
                },
                0=>break,
                n if n>0 && !paused=>{
                    let method=match n>>24 {
                        1=>"nativeTouchPressed",2=>"nativeTouchMoved",3=>"nativeTouchReleased",_=>continue,
                    };
                    let bits=n as u32;
                    invoke(&mut rt,"Sandstorm",true,method,&[(bits>>9)&1023,bits&511,(bits>>19)&31])?;
                },
                _=>{},
            }
        }
        if paused {std::thread::sleep(std::time::Duration::from_millis(40));continue;}
        let frame=frames;
        #[cfg(sand_bench)]
        let before={sampler.begin();rt.sand_stats()};
        let begin=if adaptive || cfg!(sand_bench) {Instant::now()} else {start};
        #[cfg(sand_60)]
        GL_NS.with(|s|s.set((sample.frames%8==0).then_some(0)));
        if let Err(error)=invoke(&mut rt,renderer,false,"nativeRender",&[]) {
            #[cfg(all(art_jit,sand_bench))]
            note(&format!("render failed {} {}",cache::report(),rt.sand_imports()));
            return Err(error);
        }
        #[cfg(sand_bench)]
        let rendered={sampler.end(); Instant::now()};
        if last_save.elapsed().as_secs()>=1 {
            rt.checkpoint()?;
            last_save=Instant::now();
        }
        frames+=1;
        if frame<8 || (diagnostic && frame%10==0) {
            let n=unsafe {engine_variation()};
            note(&format!("frame {frame} pixels differing from corner {n}"));
            peak=peak.max(n);
        }
        #[cfg(any(sand_bench,sand_60))]
        let swap=Instant::now();
        match unsafe {engine_present(ctx)} {
            1=>{},
            -1=>{note("surface stopped during render");break 'render;}
            _=>return Err("EGL swap failed".into()),
        }
        #[cfg(sand_bench)]
        let presented=Instant::now();
        if diagnostic && (frames>=180 || start.elapsed().as_secs()>=45) {break;}
        #[cfg(sand_60)]
        let delay={
            sample.input+=begin.duration_since(frame_start).as_micros();
            sample.swap+=swap.elapsed().as_micros();
            if let Some(ns)=GL_NS.with(|s|s.replace(None)) {
                sample.render+=swap.duration_since(begin).as_nanos();
                sample.gl+=ns;
                sample.probes+=1;
            }
            sample.frames+=1;
            if flags&1!=0 {sample.ticks+=1; std::time::Duration::ZERO}
            else {pacer.delay(frame_start.duration_since(start),start.elapsed())}
        };
        #[cfg(not(sand_60))]
        let delay=if adaptive {
            std::time::Duration::from_nanos(33_333_333).saturating_sub(begin.elapsed())
        } else {std::time::Duration::from_millis(16)};
        if !delay.is_zero() {std::thread::sleep(delay);}
        #[cfg(sand_60)]
        if sample.frames>=60 || sample.start.elapsed().as_millis()>=1500 {
            #[cfg(target_arch="x86_64")]
            let used=cache::used();
            #[cfg(target_arch="aarch64")]
            let used=USED.load(Ordering::Relaxed);
            let mut counts=[0u64;7];
            unsafe {sand_take(counts.as_mut_ptr());}
            let n=sample.frames.max(1) as u64;
            let top=if counts[6]>0 {rt.exit_label(counts[5] as u32)} else {"-".into()};
            note(&format!("memfast={} n={n} copy={} move={} fill={} fast={} exits={} top={top}:{}",flags&4!=0,counts[0]/n,counts[1]/n,counts[2]/n,counts[3]/n,counts[4]/n,counts[6]/n));
            let line=sample.report(used);
            note(&format!("frame={frames} {}",line.replace('\n'," ")));
            if let Ok(s)=CString::new(line) {unsafe {engine_report(ctx,s.as_ptr());}}
            sample=crate::pacing::Sample::new();
            sample.filter=flags&2!=0;
        }
        #[cfg(sand_bench)]
        if let Some(report)=timing.record(frames as usize,before,rt.sand_stats(),
                [begin,rendered,swap,presented,Instant::now()]) {
            #[cfg(art_jit)]
            let report=format!("{report} {} {}",cache::report(),rt.sand_imports());
            note(&format!("{report} mode={mode} adaptive={adaptive}"));
        }
    }
    rt.checkpoint()?;
    invoke(&mut rt,renderer,true,"nativeDestroy",&[])?;
    let stats=rt.sand_stats();
    #[cfg(all(art_jit,sand_bench))]
    note(&cache::report());
    #[cfg(all(art_jit,not(sand_bench)))]
    note(&format!("translated blocks {}",BLOCKS.load(Ordering::Relaxed)));
    rt.shutdown()?;
    Ok(format!("{frames} render calls, {} GL calls, peak nonuniform pixels {peak}",stats.1))
}

#[no_mangle]
pub unsafe extern "C" fn engine_run(ctx:*mut c_void,ptr:*const u8,len:usize,diagnostic:bool,width:u32,height:u32,root:*const c_char,out:*mut u8,cap:usize) {
    let result=std::ffi::CStr::from_ptr(root).to_str().map_err(|e|e.to_string())
        .and_then(|path|run(ctx,std::slice::from_raw_parts(ptr,len),diagnostic,width,height,path))
        .unwrap_or_else(|e|format!("FAIL {e}"));
    note(&result);
    let msg:String=result.chars().filter(char::is_ascii).take(cap.saturating_sub(1)).collect();
    std::ptr::copy_nonoverlapping(msg.as_ptr(),out,msg.len());
}
