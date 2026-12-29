#include "../bridge/nameplates.h"
#include <cassert>
int main() {
    // Two 3-glyph labels and a tutorial glyph in the same draw.
    constexpr unsigned count=13*6-1;
    float xyz[count][3]={};
    uint32_t colors[count]={};
    for(unsigned j=0;j<count;j++) {
        unsigned glyph=j/6, fill=(glyph/3)%2;
        xyz[j][0]=1000+4000*(glyph/6)+300*(glyph%3)+40*fill+(j%6>=3?200:0);
        xyz[j][1]=300+40*fill;
        colors[j]=glyph==12 ? 0xffffffffu : fill ? 0xff00ff00u : 0xff000000u;
    }
    std::vector<float> result;
    auto run=[&](unsigned width,unsigned size=count) {
        return alignAllyNames((uint8_t*)xyz,(uint8_t*)colors,size,width,result);
    };
    assert(!run(854) && !run(1024,10) && !run(1024,76));
    assert(run(1024));
    for(unsigned j=0;j<count;j++) {
        float delta=j>=72?0:((j<36?1420:5420)*(1024.f/854-1));
        assert(std::abs(result[j*3]-xyz[j][0]-delta)<0.001f);
        assert(result[j*3+1]==xyz[j][1]);
    }
    colors[18]=0xffffffffu;
    assert(!run(1024,35));
    colors[18]=0xff00ff00u;
    xyz[18][0]+=1;
    assert(!run(1024,35));
    DialogueSlide slide;
    auto radio=[&](unsigned n) {
        return alignAllyNames((uint8_t*)xyz,(uint8_t*)colors,n,1024,result,&slide);
    };
    xyz[0][0]=-1080;xyz[0][1]=1400;xyz[3][0]=3228;xyz[3][1]=2940;
    xyz[6][1]=1492;xyz[12][1]=2420;xyz[18][1]=2900;
    colors[0]=colors[6]=0xbfffffffu;
    assert(radio(23) && result[0]==-5 && result[9]==4303);
    xyz[0][0]=-20;xyz[0][1]=1820;xyz[6][1]=1820;
    colors[12]=0xff000000;xyz[12][1]=120;
    assert(radio(17) && result[0]==1055 && result[33]==xyz[11][0] && result[36]==xyz[12][0]);
    assert(!radio(17));
}
