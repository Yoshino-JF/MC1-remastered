#include "../bridge/wide_hud.h"
#include <cassert>
#include <cstdio>

struct Sprite {float x,y,z; uint32_t color; float u,v;};
int main(){
    WideHud hud;
    Sprite batch[72]{};
    auto quad=[&](int n,int x,int y,int u,int v,int w,int h) {
        for(int j=0;j<4;j++){
            int dx=j<2?w:0,dy=j%2?0:h;
            batch[n*6+j]={float(x+dx),float(y+dy),0,0,(u+dx)/2048.f,(v+dy)/1024.f};
        }
    };
    auto run=[&](int n,int width=1024){
        return hud.adjust((uint8_t*)batch,(uint8_t*)batch+16,n*6-2,width,471);
    };
    int checks=0;
    for(auto &r:WideHud::weapons){
        for(int ammo=0;ammo<=r.capacity+1;ammo++){
            int n=0;
            quad(n++,775,0,148,6,186,78);
            quad(n++,778,8,r.iconX,r.iconY,r.iconW,r.iconH);
            auto digit=[&](int x,int value){quad(n++,x-15,41,826+value*15,890,15,16);};
            digit(850,4);digit(861,5);digit(872,0);
            if(ammo>=100) digit(797,ammo/100);
            if(ammo>=10) digit(808,ammo/10%10);
            if(ammo) digit(819,ammo%10);
            quad(n++,822,39,976,887,13,19);
            quad(n++,797,63,r.emptyX,r.emptyY,r.emptyW,12);
            assert(!run(n,854));
            bool filled=run(n);
            assert(filled==(ammo>0 && ammo<=r.capacity));
            checks++;
            if(!filled){assert(hud.ammoBase==-1);continue;}
            int i=(n-1)*6;
            assert(hud.ammoBase==i);
            hud.fillAmmo();
            int width=int(std::ceil(double(ammo)*r.fullW/r.capacity));
            assert(hud.vertices[i][0]==797+width && hud.vertices[i+3][0]==797);
            assert(hud.tex[i][0]*2048==r.fullX+width && hud.tex[i+3][1]*1024==r.fullY);
            assert(batch[i].x==797+r.emptyW);
            batch[6].u=0;
            assert(!run(n) && hud.ammoBase==-1);
            quad(1,778,8,r.iconX,r.iconY,r.iconW,r.iconH);
            batch[i].v=0;
            assert(!run(n) && hud.ammoBase==-1);
        }
    }
    printf("weapon HUD cases=%d\n",checks);
}
