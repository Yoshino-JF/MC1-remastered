use std::time::Duration;

const PERIOD: Duration = Duration::from_nanos(16_666_667);

pub struct Sample {
    pub start:std::time::Instant, pub frames:u32, pub ticks:u32, pub filter:bool,
    pub input:u128, pub render:u128, pub swap:u128, pub gl:u64, pub probes:u32, pub skipped:u32,
}
impl Sample {
    pub fn new()->Self {
        Self{start:std::time::Instant::now(),frames:0,ticks:0,filter:true,input:0,render:0,
             swap:0,gl:0,probes:0,skipped:0}
    }
    pub fn report(&self,used:u64)->String {
        let n=self.frames.max(1) as f64;
        let ms=n*1000.;
        let gl=self.gl as f64/self.probes.max(1) as f64/1e6;
        let cpu=(self.render as f64/self.probes.max(1) as f64/1e6-gl).max(0.);
        let mode=if self.ticks==0 {"Timer"} else if self.ticks==self.frames {"Sync"} else {"Mixed"};
        format!("{:.1} FPS (loop)  {mode}  Filter {}  skip {:.0}/f\nCPU~{cpu:.1}  GL~{gl:.1}  swap {:.1}  input {:.2} ms  JIT {:.1}/192 MiB",
            n/self.start.elapsed().as_secs_f64(),if self.filter {"on"}else{"off"},self.skipped as f64/n,
            self.swap as f64/ms,self.input as f64/ms,used as f64/1048576.)
    }
}

// Times are relative to the same monotonic clock, including time in swap.
// Absorb small scheduler overshoots without repaying load or pause time.
#[derive(Default)]
pub struct Pacer {
    next: Duration,
}

impl Pacer {
    pub fn delay(&mut self, begin: Duration, now: Duration) -> Duration {
        let anchor = if begin.saturating_sub(self.next) <= Duration::from_millis(1) {
            self.next.min(begin)
        } else {
            begin
        };
        self.next = (anchor + PERIOD).max(now);
        self.next - now
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn cpu_and_gl_share_sampling_window() {
        let mut s=Sample::new();
        s.frames=60; s.ticks=60; s.probes=8;
        s.render=96_000_000; s.gl=40_000_000;
        let line=s.report(24<<20);
        assert!(line.contains("Sync") && line.contains("CPU~7.0  GL~5.0") && line.contains("24.0/192"));
    }
    #[test]
    fn budget_includes_render_and_swap() {
        let mut p = Pacer::default();
        assert_eq!(p.delay(Duration::ZERO, Duration::from_millis(12)), Duration::from_nanos(4_666_667));
        assert_eq!(p.delay(PERIOD, PERIOD + Duration::from_millis(21)), Duration::ZERO);
    }
    #[test]
    fn scheduler_jitter_does_not_accumulate() {
        let mut p = Pacer::default();
        let mut t = Duration::ZERO;
        for _ in 0..60 {
            let done = t + Duration::from_millis(8);
            t = done + p.delay(t, done) + Duration::from_micros(300);
        }
        assert_eq!(t, PERIOD * 60 + Duration::from_micros(300));
    }
    #[test]
    fn no_catch_up_after_suspension() {
        let mut p = Pacer::default();
        p.delay(Duration::ZERO, Duration::from_secs(1));
        let resumed = Duration::from_secs(10);
        assert_eq!(p.delay(resumed, resumed + Duration::from_millis(4)), PERIOD - Duration::from_millis(4));
    }
}
