// Optional integration test linked to the staged Android x64 JIT and GLES bridge.
#include "cpu.h"
#include <bit>
#include <cstdlib>
extern "C" void sand_hud_present(bool);
extern "C" void sand_cache_event(size_t,size_t,bool){}
static void checkMeters(){
    std::vector<uint8_t> memory(4<<20);
    // Thumb BLX r4 / BX r5, with the same return PC as the original fmul.
    const uint16_t code[]={0x47a0,0x4728};
    std::memcpy(memory.data()+0x33d788,code,sizeof code);
    auto *cpu=rd_create_live(memory.data(),memory.size(),0x100000,0x380000);
    assert(cpu && rd_bind_compare(cpu,0x10000,5));
    int checked=0;
    for(auto m:WideHud{}.meters){
        int x=400,y=m.caller==0x345491?356:56;
        auto draw=[&](int width) {
            glClear(GL_COLOR_BUFFER_BIT);
            tile(0,x+m.width,y+m.height,x,y,m.x+m.width,m.emptyY+m.height,m.x,m.emptyY);
            if(width) tile(1,x+width,y+m.height,x,y,m.x+width,m.fullY+m.height,m.x,m.fullY);
            call("glDrawElements",{GL_TRIANGLES,width?12u:6u,GL_UNSIGNED_SHORT,offsetof(Batch,indices)});
            std::vector<unsigned> buf(m.width*m.height);
            glReadPixels(x,471-y-m.height,m.width,m.height,GL_RGBA,GL_UNSIGNED_BYTE,buf.data());
            assert(!sand_present_check());
            sand_hud_present(true);
            return buf;
        };
        auto empty=draw(0);
        assert(empty!=draw(m.width));
        for(float pct:{0.f,.25f,.5f,1.f,.75f,.1f,0.f}){
            int width=int(std::ceil(pct*m.width));
            auto expected=draw(width);
            for(int partial:{0,13}){
                rd_state r{};
                r.r[0]=std::bit_cast<uint32_t>(float(m.width));
                r.r[1]=std::bit_cast<uint32_t>(pct);
                r.r[4]=0x10000;r.r[5]=0x1fff0;
                r.r[13]=0x390000;r.r[15]=0x33d788;r.cpsr=0x30;
                std::memcpy(memory.data()+r.r[13]+68,&m.caller,4);
                int result=rd_run(cpu,&r,1000);
                assert(result==RD_HOST && r.r[15]==0x1fff0 && r.r[0]==std::bit_cast<uint32_t>(pct*m.width));
                assert(draw(partial)==expected);
                assert(draw(0)==empty);
                ++checked;
            }
        }
    }
    rd_destroy(cpu);
    printf("JIT/GLES meter checks passed: %d\n",checked);
}
