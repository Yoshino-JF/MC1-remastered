use crate::{bundle::Linked, direct::Roots, hle::gl::GL_FUNCS, mem::Memory, platform::{Platform, JValue}};
use std::ffi::c_void;

const CLASS:&str="local/sand/lab/Probe";

extern "C" {
    fn sand_gl(name:*const u8, len:usize, base:*mut u8, size:usize, args:*const u32) -> u32;
    fn sand_aspect(ctx:*mut c_void,width:i32,height:i32) -> i32;
    fn sand_pattern(ctx:*mut c_void,dst:*mut u8,size:usize) -> bool;
}

struct Probe {
    ctx:*mut c_void,
    pattern:[u8;20],
}

impl Platform for Probe {
    fn log(&mut self, _: &str) {}
    fn now_ms(&mut self) -> f64 { 0.0 }
    fn wall_time(&mut self) -> f64 { 0.0 }
    fn file_size(&mut self, path:&str) -> Option<u64> {
        (path=="pattern.rgba").then_some(self.pattern.len() as u64)
    }
    fn file_read(&mut self, path:&str, offset:u64, dst:&mut [u8]) -> usize {
        if path!="pattern.rgba" || offset>=self.pattern.len() as u64 {return 0;}
        let data=&self.pattern[offset as usize..];
        let n=data.len().min(dst.len());
        dst[..n].copy_from_slice(&data[..n]);
        n
    }
    fn save_load(&mut self, _: &str) -> Option<Vec<u8>> { None }
    fn save_store(&mut self, _: &str, _: &[u8]) {}
    fn save_delete(&mut self, _: &str) {}
    fn java_call(&mut self, class:&str, name:&str, sig:&str, args:&[JValue]) -> JValue {
        match (class,name,sig,args) {
            (CLASS,"aspect","(II)I",[JValue::Int(w),JValue::Int(h)]) =>
                JValue::Int(unsafe {sand_aspect(self.ctx,*w,*h)}),
            _ => JValue::Object(0),
        }
    }
    fn gl(&mut self, mem:&mut Memory, id:u32, args:&[u32]) -> u32 {
        let name=GL_FUNCS.get(id as usize).copied().unwrap_or("unknown");
        let mut a=[0u32;12];
        a[..args.len()].copy_from_slice(args);
        let bytes=mem.slice_mut(0,crate::mem::GUEST_SIZE);
        unsafe {sand_gl(name.as_ptr(),name.len(),bytes.as_mut_ptr(),bytes.len(),a.as_ptr())}
    }
}

fn run(ctx:*mut c_void,image:&[u8]) -> Result<u32,String> {
    let mut host=Probe{ctx,pattern:[0;20]};
    if !unsafe {sand_pattern(ctx,host.pattern.as_mut_ptr(),host.pattern.len())} {
        return Err("cannot read test asset".into());
    }
    let roots=Roots::new("local.sand.lab","/sdcard/gameloft/games/sandstorm/")?;
    let mut rt=Linked::link(&[image])?.attach(roots,Box::new(host),false)?;
    rt.start(&["libfixture.so"])?;
    let mut invoke=|method:&str,sig:&str,args:&[i32],expected:i32| -> Result<(),String> {
        let value=rt.call_static_ints(CLASS,method,sig,args)?;
        if value!=Some(expected) {return Err(format!("{method} returned {value:?}, expected {expected}"));}
        Ok(())
    };
    invoke("init","(IIIII)I",&[0,1,800,480,0],0)?;
    invoke("render","()I",&[],0)?;
    invoke("pause","()I",&[],0)?;
    invoke("render","()I",&[],-1)?;
    invoke("resize","(II)I",&[854,480],0)?;
    invoke("resume","()I",&[],0)?;
    invoke("render","()I",&[],0)?;
    invoke("destroy","()I",&[],2)?;
    invoke("render","()I",&[],-1)?;
    rt.shutdown()?;
    Ok(0)
}

#[no_mangle]
pub unsafe extern "C" fn sand_test(ctx:*mut c_void,thumb:bool, error:*mut u8, capacity:usize) -> u32 {
    let image:&[u8]=if thumb {include_bytes!("thumb.so")} else {include_bytes!("arm.so")};
    match run(ctx,image) {
        Ok(result)=>result,
        Err(message)=>{
            let n=message.len().min(capacity.saturating_sub(1));
            std::ptr::copy_nonoverlapping(message.as_ptr(),error,n);
            999
        }
    }
}
