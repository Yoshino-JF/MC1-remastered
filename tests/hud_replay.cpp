#include "../bridge/surface.h"
#include "../bridge/wide_hud.h"
#include <GLES/gl.h>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <initializer_list>

extern "C" uint32_t sand_gl(const char*,size_t,uint8_t*,size_t,const uint32_t*);
extern "C" void sand_screen(unsigned,unsigned,unsigned,unsigned);
extern "C" void sand_check_mode(unsigned);
extern "C" const char *bridge_error();
extern "C" GLenum sand_present_check();

struct Sprite {float x,y,z; uint32_t color; float u,v;};
struct Batch {unsigned pad; Sprite sprites[192]; uint16_t indices[192];} batch{};
static void call(const char* key,std::initializer_list<uint32_t> a) {
    uint32_t args[12]{};
    std::memcpy(args,a.begin(),a.size()*4);
    sand_gl(key,std::strlen(key),(uint8_t*)&batch,sizeof batch,args);
    assert(!*bridge_error());
}
static void tile(int n,int r,int b,int l,int t,int u,int v,int s,int q,unsigned c=0xffffffff) {
    for(int k=0;k<4;k++)
        batch.sprites[6*n+k]={float(k<2?r:l),float(k%2?t:b),0,c,(k<2?u:s)/2048.f,(k%2?q:v)/1024.f};
    int j=0;
    for(unsigned i:{0,1,2,2,1,3}) batch.indices[n*6+j++]=n*6+i;
}
#ifdef CHECK_METERS
#include "meter_replay.inc"
#endif
int main() {
    Surface egl;
    assert(egl.open(1024,471));
    sand_screen(1024,471,1024,471);
    sand_check_mode(2);
    glViewport(0,0,1024,471);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrthof(0,1024,471,0,-1,1);
    glMatrixMode(GL_MODELVIEW);glLoadIdentity();
    std::vector<unsigned char> pixels(2048*1024*4);
    auto fp=std::fopen("hud.rgba","rb");assert(fp);
    assert(std::fread(pixels.data(),1,pixels.size(),fp)==pixels.size());
    std::fclose(fp);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D,1);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,2048,1024,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    call("glVertexPointer",{3,GL_FLOAT,24,4});
    call("glColorPointer",{4,GL_UNSIGNED_BYTE,24,16});
    call("glTexCoordPointer",{2,GL_FLOAT,24,20});
    for(unsigned attr:{GL_VERTEX_ARRAY,GL_COLOR_ARRAY,GL_TEXTURE_COORD_ARRAY}) call("glEnableClientState",{attr});
    int cases=0;
    for(int filter:{GL_NEAREST,GL_LINEAR}) {
      glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter);
      glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
      for(const auto &r:WideHud::weapons)
      for(int rounds:{r.capacity,r.capacity-1,r.capacity/2,1,0,r.capacity}) {
        glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);
        int n=0;
        tile(n++,427,241,0,0,1377,242,950,1,0x80ffffff);
        tile(n++,854,241,427,0,950,242,1377,1,0x80ffffff);
        tile(n++,427,481,0,240,1377,1,950,242,0x80ffffff);
        tile(n++,854,481,427,240,950,1,1377,242,0x80ffffff);
        tile(n++,961,78,775,0,334,84,148,6);
        int iconLeft=868-r.iconW/2,iconTop=39-r.iconH/2;
        tile(n++,iconLeft+r.iconW,iconTop+r.iconH,iconLeft,iconTop,r.iconX+r.iconW,r.iconY+r.iconH,r.iconX,r.iconY);
        auto digit=[&](int x,int d) { tile(n++,x,57,x-15,41,841+15*d,906,826+15*d,890); };
        digit(850,4); digit(861,5); digit(872,0);
        if(rounds>=100) digit(797,rounds/100);
        if(rounds>=10) digit(808,rounds/10%10);
        if(rounds) digit(819,rounds%10);
        tile(n++,835,58,822,39,989,906,976,887);
        int left=r.emptyW==37?829:797;
        tile(n++,left+r.emptyW,75,left,63,r.emptyX+r.emptyW,r.emptyY+12,r.emptyX,r.emptyY);
        // Alternate isolated ammo batches and complete weapon panels.
        int shift=filter==GL_LINEAR?23:0;
        int slash=n-2;
        if(shift) {
            tile(n++,965,75,940,50,1044,361,1020,336);
            tile(n++,989,71,973,55,872,906,856,890);
        }
        call("glDrawElements",{GL_TRIANGLES,unsigned(6*n),GL_UNSIGNED_SHORT,offsetof(Batch,indices)});
        assert(!sand_present_check());
        glReadPixels(0,0,1024,471,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        auto red=[&](int x,int y){return pixels[((470-y)*1024+x)*4];};
        int yellow=0;
        for(int x=797+shift;x<887+shift;x++) if(red(x,68)>190) yellow++;

        for(int y=0;y<471;++y) for(int x=0;x<1024;++x) {
            if(y<78 && x>=760+shift && (shift || x<975)) continue;
            if(red(x,y)<120 || red(x,y)>135) {
                fprintf(stderr,"flash mismatch (%d,%d) red=%d filter=%d\n",x,y,red(x,y),filter);
                return 1;
            }
        }
        if(r.capacity==30) assert(yellow==rounds);
        // Reference draw: omit slash recognition, append a pre-clipped
        // full sprite, compare the entire bar with the compatibility draw.
        unsigned char reference[91*12*4];
        batch.sprites[slash*6].u=0;
        int w=int(std::ceil(double(r.fullW)*rounds/r.capacity));
        if(w) tile(n++,left+w,75,left,63,r.fullX+w,r.fullY+12,r.fullX,r.fullY);
        glClear(GL_COLOR_BUFFER_BIT);
        call("glDrawElements",{GL_TRIANGLES,unsigned(6*n),GL_UNSIGNED_SHORT,offsetof(Batch,indices)});
        left+=shift;
        glReadPixels(left,471-75,r.emptyW,12,GL_RGBA,GL_UNSIGNED_BYTE,reference);
        assert(!sand_present_check());
        for(int i=0;i<12;++i) for(int j=0;j<r.emptyW*4;++j) {
            auto ref=reference[i*r.emptyW*4+j],actual=pixels[((471-75+i)*1024+left)*4+j];
            if(ref!=actual) {
                fprintf(stderr,"icon=%d rounds=%d filter=%d row=%d byte=%d ref=%u actual=%u\n",
                        r.iconX,rounds,filter,i,j,ref,actual);
                return 1;
            }
        }
        ++cases;
      }
    }
    // Replay the right-side controls from the 1024x471 training range.
    glClearColor(.4f,.4f,.4f,1);glClear(GL_COLOR_BUFFER_BIT);
    tile(0,1006,481,912,369,727,1016,820,904);
    tile(1,1004,472,959,426,151,841,106,795);
    tile(2,961,78,775,0,334,84,148,6);
    tile(3,959,63,778,8,199,163,18,108);
    auto digit=[&](int n,int x,int d){tile(n,x,57,x-15,41,841+15*d,906,826+15*d,890);};
    digit(4,850,4);digit(5,861,1);digit(6,872,5);digit(7,808,3);digit(8,819,0);
    tile(9,835,58,822,39,989,906,976,887);
    tile(10,888,75,797,63,100,891,9,879);
    tile(11,965,75,940,50,1044,361,1019,336);
    tile(12,962,71,946,55,976,356,960,340);
    tile(13,959,71,947,55,854,906,842,890);
    tile(14,989,71,973,55,1008,356,992,340);
    tile(15,989,71,973,55,872,906,856,890);
    call("glDrawElements",{GL_TRIANGLES,96,GL_UNSIGNED_SHORT,offsetof(Batch,indices)});
    glReadPixels(768,0,256,471,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    assert(!sand_present_check());
    auto edge=[&](int start,int end){
        int changed=0;
        for(int y=start;y<end;y++) if(pixels[(y*256+255)*4]!=102) changed++;
        return changed;
    };
    assert(edge(0,110)>20 && edge(471-78,471)>20);
    auto dump=std::fopen("corners.rgba","wb");assert(dump);
    assert(std::fwrite(pixels.data(),1,256*471*4,dump)==256*471*4);
    std::fclose(dump);
#ifdef CHECK_METERS
    checkMeters();
#endif
    printf("GLES HUD pixel comparisons passed: %d\n",cases);
}
