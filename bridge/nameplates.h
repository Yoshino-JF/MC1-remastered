#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

struct DialogueSlide {
    float dx=0;
    uint32_t tint=0;
};

// HD 3.4.2 projects ally labels into an 854-wide viewport. The SWF renderer
// batches black outlines, green fills and unrelated HUD glyphs in one strip.
inline bool alignAllyNames(const uint8_t* positions,const uint8_t* colors,
                           unsigned count,unsigned width,std::vector<float>& copy,
                           DialogueSlide* slide=nullptr) {
    if(width<=854 || count<11 || count>4096 || count%6!=5) return false;
    auto color=[&](unsigned glyph) {
        uint32_t c;
        std::memcpy(&c,colors+glyph*24,4);
        return c;
    };
    auto value=[&](unsigned v,unsigned axis) {
        float f;
        std::memcpy(&f,positions+12*v+axis*4,4);
        return f;
    };
    bool changed=false;
    const unsigned glyphs=(count+1)/6;
    // The radio portrait and its caption use separate SWF strips. Retain
    // the original alpha animation but pin both to the fully open position.
    // Units here are SWF twips, not screen pixels.
    if(slide && count==23 && value(0,0)<-5 && value(0,0)>=-4320 &&
       value(0,1)==1400 && value(3,1)==2940 && value(3,0)-value(0,0)==4308 &&
       value(6,1)==1492 && value(12,1)==2420 && value(18,1)==2900 &&
       (color(0)&0xffffff)==0xffffff && color(0)!=0xffffffffu) {
        *slide={-5-value(0,0),color(0)};
        copy.resize(count*3);
        std::memcpy(copy.data(),positions,count*12);
        for(unsigned v=0;v<count;v++) copy[v*3]+=slide->dx;
        return true;
    }
    if(slide && slide->dx && color(0)==slide->tint && value(0,1)>=1500 && value(0,1)<2850) {
        unsigned end=0;
        while(end/6<glyphs && color(end/6)==slide->tint &&
              value(end,1)>=1500 && value(end,1)<2850) end+=6;
        // The last vertex of each six-vertex group begins the next glyph.
        copy.resize(count*3);
        std::memcpy(copy.data(),positions,count*12);
        for(unsigned v=0;v+1<end;v++) copy[v*3]+=slide->dx;
        changed=true;
        *slide={};
    }
    for(unsigned i=0;i<glyphs;) {
        unsigned start=i;
        while(i<glyphs && color(i)==0xff000000u) ++i;
        if(i==start) {++i;continue;}
        unsigned n=i-start;
        if(n>16 || n>glyphs-i) continue;
        bool match=true;
        for(unsigned k=0;k<n;k++) {
            if(color(i+k)!=0xff00ff00u ||
               value(6*(i+k),0)-value(6*(start+k),0)!=40.f ||
               value(6*(i+k),1)-value(6*(start+k),1)!=40.f) {
                match=false;
                break;
            }
        }
        if(!match) continue;
        unsigned first=start*6,end=(i+n)*6-1;
        // Include the repeated endpoint on the correct side of a strip join.
        if(first && value(first-1,0)==value(first,0) && value(first-1,1)==value(first,1)) --first;
        if(end<count && value(end,0)==value(end-1,0) && value(end,1)==value(end-1,1)) ++end;
        float left=value(first,0),right=left;
        for(unsigned v=first;v<end;v++) {
            float x=value(v,0);
            left=std::min(left,x);right=std::max(right,x);
        }
        const float dx=(left+right)*0.5f*(width/854.f-1.f);
        if(!std::isfinite(dx)) continue;
        if(!changed) {
            copy.resize(count*3);
            std::memcpy(copy.data(),positions,count*12);
            changed=true;
        }
        for(unsigned v=first;v<end;v++) copy[3*v]+=dx;
        i+=n;
    }
    return changed;
}
