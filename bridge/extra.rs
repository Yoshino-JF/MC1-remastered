// ARM compiler-rt arm/fixsfsi.S: truncate towards zero, saturate overflow,
// return zero for either NaN sign. Keep the result's two's-complement bits in r0.
pub(super) fn sand_f2iz(e: &mut Emu) -> Flow {
    let value = e.arg_f32(0) as i32;
    e.ret(value as u32);
    Flow::Ret
}

fn sand_compare(e: &mut Emu) -> Flow {
    let a=e.arg_f64(0);
    let b=e.arg_f64(2);
    e.ret((a.is_nan() || b.is_nan()) as u32);
    Flow::Ret
}
fn sand_min(e: &mut Emu) -> Flow {
    let (a,b)=(e.arg_f64(0),e.arg_f64(2));
    e.ret_f64(if a==0. && b==0. {f64::from_bits(a.to_bits() | b.to_bits())} else {a.min(b)});
    Flow::Ret
}
fn sand_max(e: &mut Emu) -> Flow {
    let (a,b)=(e.arg_f64(0),e.arg_f64(2));
    e.ret_f64(if a==0. && b==0. {f64::from_bits(a.to_bits() & b.to_bits())} else {a.max(b)});
    Flow::Ret
}
// Only canonicalize the known virtual data root.
fn sand_realpath(e: &mut Emu) -> Flow {
    const ROOT:&[u8]=b"/sdcard/gameloft/games/sandstorm";
    let (p,out)=(e.arg(0),e.arg(1));
    let end=crate::mem::GUEST_SIZE as u32;
    let mut result=0;
    if p>0 && p<end && out>0 && out<end-ROOT.len() as u32 {
        let bytes=e.mem.slice(p,4096);
        if let Some(n)=bytes.iter().position(|&x| x==0) {
            let path=&bytes[..n];
            if path==ROOT || path.strip_suffix(b"/")==Some(ROOT) {
                e.mem.write_cstr(out,ROOT);
                result=out;
            }
        }
    }
    e.ret(result);
    Flow::Ret
}
