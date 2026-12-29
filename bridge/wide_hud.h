#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

// HD 3.4.2 HUD batches. Each quad occupies the first four vertices of a
// six-vertex slot, except the final slot which has no trailing padding.
struct WideHud {
    using Vertex=std::array<float,3>;
    std::vector<Vertex> vertices;

    struct Target {int x,y,rx,ry,dx,dy;};
    struct Delta {int x=0,y=0;};
    Target drawn{},visible{};
    std::array<Target,2> corners{},shownCorners{};
    std::array<Delta,32> fingers{};
    // Caller return addresses include the 0x100000 image base and Thumb bit.
    // Heat and ActionMeter share artwork, so an atlas match alone is unsafe.
    struct Meter {
        uint32_t caller;
        int x,emptyY,fullY,width,height;
        int pixels=-1,base=-1;
    };
    std::array<Meter,3> meters{{
        {0x346bdd,392,70,97,168,18},
        {0x345491,392,70,97,168,18},
        {0x346a83,1615,694,677,433,13}
    }};
    void observe(uint32_t caller,float width,float fraction) {
        for(auto &m:meters) if(m.caller==caller) {
            m.pixels=width==m.width && std::isfinite(fraction)
                ?int(std::ceil(std::clamp(fraction,0.f,1.f)*width)):-1;
        }
    }
    void fillMeter(const Meter &m) {
        float left=vertices[m.base+3][0];
        for(int j=0;j<4;j++) {
            int dx=j<2?m.pixels:0;
            vertices[m.base+j][0]=left+dx;
            tex[m.base+j]={(m.x+dx)/2048.f,(m.fullY+(j%2?0:m.height))/1024.f};
        }
    }
    void present(bool ok) {
        for(auto &m:meters) m.pixels=m.base=-1;
        if(ok) { visible=drawn; shownCorners=corners; }
        corners={};
        drawn={};
    }
    int touch(int event,int w,int h) {
        if(event<=0 || event>>24>3 || w<=854) return event;
        int kind=event>>24, x=(event>>9)&1023,y=event&511;
        auto &d=fingers[(event>>19)&31];
        if(kind==1) {
            d={};
            if(visible.rx && std::abs(x-visible.x)<=visible.rx && std::abs(y-visible.y)<=visible.ry)
                d={visible.dx,visible.dy};
            for(const auto &t:shownCorners)
                if(t.rx && std::abs(x-t.x)<=t.rx && std::abs(y-t.y)<=t.ry)
                    d={t.dx,t.dy};
        }
        x=std::clamp(x-d.x,0,w-1);
        y=std::clamp(y-d.y,0,h-1);
        if(kind==3) d={};
        return (event&~0x7ffff)|(x<<9)|y;
    }
    // Positions and UVs can be interleaved with the other HUD controls.
    std::vector<std::array<float,2>> tex;
    // The guest clips the filled strip away on wide displays. Reuse the
    // empty strip's four vertices, color and texture for a second draw.
    int ammoBase=-1;
    struct Weapon {
        int iconX,iconY,iconW,iconH,emptyX,emptyY,emptyW,fullX,fullY,fullW,capacity;
    };
    static constexpr Weapon weapons[]={
#include "weapon_hud.inc"
    };
    int ammoWidth=0,ammoX=0,ammoY=0;
    void fillAmmo() {
        for(unsigned j=0;j<4;j++) {
            unsigned i=unsigned(ammoBase)+j;
            bool right=j<2;
            vertices[i][0]=vertices[ammoBase+3][0]+(right?ammoWidth:0);
            tex[i][0]=(ammoX+(right?ammoWidth:0))/2048.f;
            tex[i][1]=(ammoY+(j%2?0:12))/1024.f;
        }
    }
    bool adjust(const uint8_t* pos,const uint8_t* uv,unsigned count,int w,int h) {
        ammoBase=-1;
        for(auto &m:meters) m.base=-1;
        if(w<=854 || count<4 || count>1536 || count%6!=4) return false;
        auto read=[](const uint8_t* p,unsigned i) {
            std::array<float,2> xy;
            std::memcpy(xy.data(),p+24*i,8);
            return xy;
        };
        auto tile=[&](unsigned i,int x,int y,int u,int v) {
            auto t=read(uv,i);
            return std::abs(t[0]*1024-x)<0.51f && std::abs(t[1]*1024-y)<0.51f &&
                   std::abs(read(uv,i+3)[0]*1024-u)<0.51f && std::abs(read(uv,i+3)[1]*1024-v)<0.51f;
        };
        bool copied=false;
        auto prepare=[&]() {
            if(copied) return;
            vertices.resize(count);
            tex.resize(count);
            for(unsigned i=0;i<count;i++) tex[i]=read(uv,i);
            for(unsigned i=0;i<count;i++) std::memcpy(vertices[i].data(),pos+24*i,12);
            copied=true;
        };
        // Numbers.sprite contains ten 15x16 digit cells at (826,890).
        // Magazine digits end before the slash. Reserve digits follow it
        // spatially, but arrive first in the batch.
        auto digit=[&](unsigned i,float right) -> int {
            const auto a=read(pos,i),b=read(pos,i+3);
            if(a[0]!=right || a[1]!=57 || b[0]!=right-15 || b[1]!=41) return -1;
            const auto t=read(uv,i+3);
            float cell=(t[0]*2048-826)/15;
            if(!(cell>=-0.08f && cell<=9.08f && std::abs(cell-std::round(cell))<0.08f &&
                 std::abs(t[1]*1024-890)<0.51f)) return -1;
            return int(std::round(cell));
        };
        // Do not carry the last weapon across frames or HUD batches.
        const Weapon *weapon=nullptr;
        auto sprite=[&](unsigned i,int x,int y,int width,int height) {
            auto br=read(uv,i),tl=read(uv,i+3);
            return std::abs(tl[0]*2048-x)<0.51f && std::abs(tl[1]*1024-y)<0.51f &&
                   std::abs(br[0]*2048-x-width)<0.51f && std::abs(br[1]*1024-y-height)<0.51f;
        };
        int magazine=0;
        for(unsigned i=0;i+3<count;i+=6) {
            const auto a=read(pos,i), b=read(pos,i+3);
            // Mirrored corner and the sight glyph travel together. The
            // original art bleeds one row past the 480-high viewport.
            if(i+9<count && a[0]-b[0]==94 && a[1]-b[1]==112 && b[0]>w/2 &&
               tile(i,364,1016,410,904) && tile(i+6,76,841,53,795)) {
                prepare();
                int dx=w-int(a[0]),dy=h+1-int(a[1]);
                for(unsigned j:{i,i+6}) for(unsigned k=0;k<4;k++) {
                    vertices[j+k][0]+=dx;
                    vertices[j+k][1]+=dy;
                }
                corners[0]={w-47,h-55,47,56,dx,dy};
            }
            // The ring artwork is centered 105 px from its left edge.
            // Keep the stick's original travel and touch origin (163,361).
            if(i+9<count && a[0]==250 && b[0]==46 && a[1]==462 && b[1]==260 &&
               tile(i,801,211,699,9) && tile(i+6,58,486,8,386)) {
                prepare();
                for(unsigned k=0;k<4;k++) vertices[i+k][0]+=12;
            }
            if(a[1]-b[1]==18 || a[1]-b[1]==13) {
                for(auto &m:meters) {
                    if(m.pixels<0 || a[0]-b[0]!=m.width || a[1]-b[1]!=m.height ||
                       (m.height==18 && (b[1]<h/2)!=(m.caller==0x346bdd)) ||
                       !sprite(i,m.x,m.emptyY,m.width,m.height)) continue;
                    prepare();
                    m.base=int(i);
                    // A narrower viewport can still emit a clipped part.
                    // Reuse that quad in place to preserve its tint and order.
                    if(i+9<count) {
                        auto end=read(uv,i+6),start=read(uv,i+9);
                        if(std::abs(start[0]*2048-m.x)<0.51f &&
                           std::abs(start[1]*1024-m.fullY)<0.51f &&
                           std::abs(end[1]*1024-m.fullY-m.height)<0.51f &&
                           end[0]>=start[0] && end[0]*2048<=m.x+m.width+0.51f) {
                            m.base+=6;
                            for(int k=0;k<4;k++) vertices[m.base+k][0]=b[0];
                            fillMeter(m);
                            m.base=-1;
                        }
                    }
                }
            }
            if(a[0]==427 && a[1]==241 && b[0]==0 && b[1]==0 && i+21<count &&
               tile(i,688,242,475,1) && tile(i+6,475,242,688,1) &&
               tile(i+12,688,1,475,242) && tile(i+18,475,1,688,242)) {
                // The two 241-high rows overlap at y=240. Use one shared
                // edge to avoid double blending during the flash fade.
                prepare();
                for(unsigned j=0;j<4;j++) for(unsigned k=0;k<4;k++) {
                    auto &p=vertices[i+j*6+k];
                    p[0]=p[0]*w/854.f;
                    p[1]=p[1]==0?0:p[1]==481?float(h):h*.5f;
                    // Row 242 is transparent padding. An odd viewport
                    // height puts a pixel center exactly on this seam.
                    auto &v=tex[i+j*6+k][1];
                    v=std::min(v,241.5f/1024.f);
                }
                i+=18;
                continue;
            }
            if(a[1]==78 && b[1]==0 && i+9<count && sprite(i,148,6,186,78)) {
                // The selector extends 32 px beyond the original 186 px
                // backing. Anchor the entire group, widening only the backing.
                // Match both the panel and its selection frame before moving.
                unsigned end=i+6;
                bool selector=false;
                while(end+3<count) {
                    auto br=read(pos,end),tl=read(pos,end+3);
                    if(tl[0]<b[0]-16 || br[0]>b[0]+222 || tl[1]<0 || br[1]>78) break;
                    if(tile(end,522,361,510,336)) selector=true;
                    end+=6;
                }
                if(selector && b[0]>w/2 && a[0]-b[0]==186) {
                    prepare();
                    int dx=w-226-int(b[0]);
                    for(unsigned j=i;j<end;j+=6) for(unsigned k=0;k<4;k++)
                        vertices[j+k][0]+=dx;
                    vertices[i][0]=vertices[i+1][0]=float(w);
                    corners[1]={w-113,39,113,39,dx,0};
                }
                magazine=0;
                weapon=nullptr;
                for(const auto &row:weapons) {
                    if(sprite(i+6,row.iconX,row.iconY,row.iconW,row.iconH)) {
                        weapon=&row;
                        break;
                    }
                }
            }
            if(weapon && i>=6 && a[1]==58 && tile(i,494,906,488,887)) {
                magazine=0;
                for(unsigned place=1,j=i;place<=100 && j>=6;place*=10) {
                    j-=6;
                    int value=digit(j,b[0]-3-11*((i-j)/6-1));
                    if(value<0) break;
                    magazine+=value*place;
                }
            }
            if(weapon && magazine>0 && magazine<=weapon->capacity &&
               a[1]==75 && b[1]==63 && a[0]-b[0]==weapon->emptyW &&
               sprite(i,weapon->emptyX,weapon->emptyY,weapon->emptyW,12)) {
                prepare();
                ammoBase=int(i);
                ammoX=weapon->fullX;
                ammoY=weapon->fullY;
                // Match MenuControl::SetClip's upward rounding, including
                // the last round in a 100-round belt on a 90-pixel strip.
                ammoWidth=(weapon->fullW*magazine+weapon->capacity-1)/weapon->capacity;
                weapon=nullptr;
            }
            if(a[0]==427 && a[1]==240 && b[0]==0 && b[1]==0 && i+21<count &&
               tile(i,1024,241,810,1) && tile(i+6,810,241,1024,1) &&
               tile(i+12,1024,1,810,241) && tile(i+18,810,1,1024,241)) {
                prepare();
                for(unsigned j=0;j<4;j++) for(unsigned k=0;k<4;k++) {
                    auto &p=vertices[i+j*6+k];
                    p[0]=p[0]*w/854.f;
                    p[1]=p[1]*h/480.f;
                }
                i+=18;
                continue;
            }
            const bool vault=a[0]-b[0]==90 && a[1]==438 && b[1]==348 && tile(i,751,724,706,634);
            const bool jump=a[0]-b[0]==102 && a[1]==276 && b[1]==165 && tile(i,125,600,74,489);
            if(!(vault || jump) || !(b[0]>=0 && a[0]<=w)) continue;
            prepare();
            const int x=w/2, y=vault?h-87:h/2-20;
            const int dx=x-int((a[0]+b[0])/2),dy=y-int((a[1]+b[1])/2);
            drawn={x,y,vault?45:51,vault?45:56,dx,dy};
            for(unsigned k=0;k<4;k++) {
                vertices[i+k][0]+=dx;
                vertices[i+k][1]+=dy;
            }
            // The game clips the animated fill at x=472 in the original
            // viewport. Restore the full horizontal span, preserving its height.
            if(vault && i+9<count) {
                auto end=read(pos,i+9);
                auto top=read(uv,i+9);
                if(read(pos,i+6)[0]==472 && read(pos,i+6)[1]==438 &&
                   end[0]==b[0] && end[1]>=348 && end[1]<=438 &&
                   std::abs(top[0]*1024-706)<0.51f &&
                   std::abs(read(uv,i+6)[1]*1024-725)<0.51f) {
                    for(unsigned k=0;k<4;k++) {
                        vertices[i+6+k][0]=vertices[i+k][0];
                        vertices[i+6+k][1]+=dy;
                        tex[i+6+k][0]=tex[i+k][0];
                    }
                    i+=6;
                }
            }
        }
        return copied;
    }
};

