// Added to the staged bundle only. The caller chooses a DEX-verified receiver
// kind and retains one handle per Java class or instance across calls.
impl Runtime {
    #[cfg(sand_60)]
    pub(crate) fn exit_label(&self,id:u32)->String {
        self.emu.hle.thunk_name(id).to_string()
    }
    #[cfg(art_jit)]
    pub(crate) fn sand_activate_jit(&mut self)->Result<(),String> {
        if self.phase!=Phase::Ready {return Err("runtime not ready".into());}
        if self.emu.native.is_none() {
            let mut cpu=Engine::attach(&mut self.emu)?;
            cpu.begin_frame(self.emu.icount);
            self.emu.native=Some(cpu);
        }
        Ok(())
    }
    pub(crate) fn sand_frame(&mut self) {
        #[cfg(art_jit)]
        if let Some(cpu)=self.emu.native.as_mut() {
            // PAK and font loads can occur on any menu transition. Retain
            // RetroDroid's bounded preview limits per frame (1B ops / 5M entries).
            cpu.preview=true;
        }
        self.begin_frame();
    }
    pub(crate) fn sand_handle(&mut self, class:&str, instance:bool) -> u32 {
        use crate::hle::jni::JObj;
        let obj=if instance {JObj::Other(class.into())} else {JObj::Class(class.into())};
        self.emu.hle.jni.new_obj(obj)
    }
    pub(crate) fn sand_jni(&mut self, symbol:&str, receiver:u32, args:&[u32])->Result<u32,String> {
        let mut words=vec![self.emu.hle.jni.env,receiver];
        words.extend_from_slice(args);
        self.call("libsandstorm.so",symbol,&words)
    }
    pub(crate) fn sand_stats(&self)->(u64,u64) {
        (self.emu.icount,self.emu.hle.gl.calls as u64)
    }
    #[cfg(all(art_jit,sand_bench))]
    pub(crate) fn sand_imports(&self)->String {
        let entries=self.emu.native.as_ref().map_or(0,|cpu|cpu.sand_entries());
        format!("jit_last_entries={entries} {}",crate::timing::imports(&self.emu))
    }
}
