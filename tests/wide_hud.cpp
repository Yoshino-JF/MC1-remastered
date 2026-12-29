#include "../bridge/wide_hud.h"
#include <cassert>
struct Sprite {float x,y,z; uint32_t color; float u,v;};
int main() {
    WideHud hud;
    Sprite batch[46]={};
    auto tile=[&](unsigned slot,int r,int b,int l,int t,int u,int v,int s,int q) {
        for(unsigned k=0;k<4;k++)
            batch[slot*6+k]={float(k<2?r:l),float(k%2?t:b),0,0,(k<2?u:s)/1024.f,(k%2?q:v)/1024.f};
    };
    tile(0,427,240,0,0,1024,241,810,1);
    tile(1,854,240,427,0,810,241,1024,1);
    tile(2,427,480,0,240,1024,1,810,241);
    tile(3,854,480,427,240,810,1,1024,241);
    tile(4,250,462,46,260,801,211,699,9);
    tile(5,548,438,458,348,751,724,706,634);
    tile(6,472,438,458,352,713,725,706,639);
    auto run=[&](int n,int w=1024,int h=471) {
        return hud.adjust((uint8_t*)batch,(uint8_t*)batch+16,n,w,h);
    };
    assert(!run(40,854,480) && !run(16) && !run(39));
    assert(run(40));
    auto &p=hud.vertices;
    assert(p[0][0]==512 && p[0][1]==235.5f && p[18][0]==1024 && p[18][1]==471);
    assert(p[24][0]==250 && p[24][1]==462 && p[30][0]==557 && p[30][1]==429);
    assert(p[36][0]==557 && p[39][0]==467 && p[39][1]==343 && hud.tex[36][0]==751/1024.f);
    assert(batch[36].x==472 && batch[18].x==854);
    auto word=[](int kind,int slot,int x,int y){return (kind<<24)|(slot<<19)|(x<<9)|y;};
    auto touch=[&](int kind,int slot,int x,int y){return hud.touch(word(kind,slot,x,y),1024,471);};
    hud.present(true);
    assert(touch(1,0,153,355)==word(1,0,153,355));
    assert(touch(1,1,512,384)==word(1,1,503,393));
    hud.present(true);
    assert(touch(2,1,520,385)==word(2,1,511,394));
    assert(touch(3,1,520,385)==word(3,1,511,394));
    assert(touch(1,1,512,384)==word(1,1,512,384));
    tile(0,654,276,552,165,125,600,74,489);
    assert(run(4));
    assert(p[0][0]==563 && p[3][0]==461);
    hud.present(true);
    assert(touch(1,2,512,215)==word(1,2,603,220));
    assert(touch(2,0,512,215)==word(2,0,512,215));
    assert(touch(3,2,1020,470)==word(3,2,1023,470));
    batch[0].u=0;
    assert(!run(4));
    tile(0,250,462,46,260,801,211,699,9);
    for(int x:{163,78,250}) {
        tile(1,x+50,411,x-50,311,58,486,8,386);
        assert(!run(10,854,480));
        assert(run(10));
        assert(p[3][0]+105==163 && p[0][0]==262);
        assert(p[6][0]==x+50 && p[9][0]==x-50);
    }
    batch[6].u=0;
    assert(!run(10));
    tile(0,1006,481,912,369,364,1016,410,904);
    tile(1,1004,472,959,426,76,841,53,795);
    tile(2,961,78,775,0,167,84,74,6);
    tile(3,959,63,778,8,100,163,9,108);
    tile(4,965,75,940,50,522,361,510,336);
    tile(5,989,71,973,55,436,906,428,890);
    tile(6,93,110,-1,-1,410,905,363,1016);
    assert(!run(40,854,480));
    assert(run(40));
    assert(p[0][0]==1024 && p[0][1]==472 && p[6][0]==1022 && p[6][1]==463);
    assert(p[12][0]==1024 && p[15][0]==798 && p[18][0]==982);
    assert(p[24][0]==988 && p[30][0]==1012 && p[36][0]==93);
    hud.present(true);
    assert(touch(1,1,999,440)==word(1,1,981,449));
    for(int dx:{-1,0,1}) for(int dy:{-1,0,1}) {
        if(!dx && !dy) continue;
        assert(touch(1,0,163,361)==word(1,0,163,361));
        for(int i=1;i<=64;i++)
            assert(touch(2,0,163+dx*i,361+dy*i)==word(2,0,163+dx*i,361+dy*i));
        assert(touch(3,0,163+dx*64,361+dy*64)==word(3,0,163+dx*64,361+dy*64));
    }
    assert(touch(1,2,1004,64)==word(1,2,981,64));
    hud.present(true);
    assert(touch(3,1,999,440)==word(3,1,981,449));
    assert(touch(3,2,1004,64)==word(3,2,981,64));
    assert(touch(1,2,1004,64)==word(1,2,1004,64));
    assert(run(40,960,480) && p[12][0]==960 && p[0][0]==960);
}
