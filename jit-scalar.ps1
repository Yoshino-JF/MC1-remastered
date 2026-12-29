# Install the shared implementation before adding game-specific instrumentation.
& ./native/rd/fast-imports.ps1 -Stage $src -Profile Extended
Set-StageText compat_cpu.cpp '#include "cpu.h"' @'
#include "cpu.h"
#include <cstdint>
extern "C" void sand_meter(uint32_t caller,uint32_t width,uint32_t fraction);
static thread_local bool sandFast=false;
static thread_local uint64_t hits[5]={};
static thread_local uint32_t exits[15360]={};
extern "C" void sand_set_fast(bool on){sandFast=on;}
extern "C" void sand_take(uint64_t *out){
    for(unsigned i=0;i<5;i++){out[i]=hits[i];hits[i]=0;}
    out[5]=out[6]=0;
    for(unsigned i=0;i<15360;i++){
        if(exits[i]>out[6]){out[5]=i;out[6]=exits[i];}
        exits[i]=0;
    }
}
'@
Set-StageText compat_cpu.cpp 'if(!rd_fast_memory(' @'
++hits[kind-21];
            if(!sandFast || !rd_fast_memory(
'@
Set-StageText compat_cpu.cpp '/* rd-memory-hit */' '++hits[3];'
Set-StageText compat_cpu.cpp '/* rd-before-scalar */' @'
if(kind>=24 && !sandFast)return false;
                // HD 3.4.2 MenuControl::SetClip, horizontal width * fraction.
                // Nine saved words then 0x24 local bytes. Observe the original
                // arguments only, without changing the guest multiplication.
                if(kind==5 && lr==0x33d78b && size>=72 && r[13]<=size-72) {
                    uint32_t caller;
                    std::memcpy(&caller,memory+r[13]+68,4);
                    sand_meter(caller,r[0],r[1]);
                }
'@
Add-Content "$src/bridge.rs" 'impl Engine {pub(crate) fn sand_entries(&self)->u32 {self.entries}}'
Set-StageText bridge.rs 'return Err("execution limit".into())' @'
return Err(format!("execution limit ops={}/{} entries={}/{}",
    emu.icount.saturating_sub(engine.frame_start),max_ops,engine.entries,max_entries))
'@

Set-StageText compat_cpu.cpp 'halt(host_slot(trap)' @'
if(trap>=0x10000 && trap<0x1f000){++hits[4];++exits[(trap-0x10000)/4];}
            halt(host_slot(trap)
'@

# Experimental builds only. Never point Fastmem at the ordinary 512 MiB Vec.
if ($Phone60 -and $env:SAND_FASTMEM_LAB -eq '1') {
    Set-StageText mem.rs 'buf: Vec<u8>,' 'buf: Arena,'
    Set-StageText mem.rs 'buf: vec![0u8; GUEST_SIZE],' 'buf: Arena::new(),'
    Add-Content "$src/mem.rs" ([IO.File]::ReadAllText("$project/engine/arena.rs"))
    Set-StageText compat_cpu.cpp '#include "cpu.h"' @'
#include "cpu.h"
#include <sys/mman.h>
#include <android/log.h>
static constexpr size_t reserveSize=(size_t(1)<<32)+65536;
static thread_local void *arena=nullptr;
extern "C" void *sand_reserve(size_t size){
    if(arena || size!=0x20000000)return nullptr;
    void *p=mmap(nullptr,reserveSize,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(p==MAP_FAILED)return nullptr;
    if(!p || mprotect(p,size,PROT_READ|PROT_WRITE)!=0){
        munmap(p,reserveSize);
        return nullptr;
    }
    arena=p;
    return p;
}
extern "C" void sand_release(void *p){
    if(p==arena)arena=nullptr;
    munmap(p,reserveSize);
}
'@
    Set-StageText compat_cpu.cpp 'cfg.page_table=pages.get();' @'
cfg.page_table=pages.get();
            if(arena && arena==m){
                cfg.fastmem_pointer=reinterpret_cast<uintptr_t>(m);
                __android_log_print(ANDROID_LOG_INFO,"SandEngine","Fastmem mapped, guarded 4 GiB");
            }
'@
}
