#define GL_GLEXT_PROTOTYPES
#include <GLES/gl.h>
#include <GLES/glext.h>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <cstring>
#include <cstdio>
#include <array>
#include <algorithm>
#include <unordered_map>
#include <vector>
#include <GlesBackend.h>
#include "matrices.h"
#include "nameplates.h"
#include "wide_hud.h"
#include <android/log.h>

// Only the built-in fixtures reach this adapter. Retain offsets, never host pointers.
enum Slot : unsigned { Position, Color, Normal, UV };
struct Attribute {
    GLuint buffer=0, offset=0, count=0, stride=0;
    GLenum type=0;
    bool enabled=false;
};

static unsigned scalarSize(GLenum type) {
    switch(type) {
        case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
        case GL_SHORT: return 2;
        case GL_FLOAT: case GL_FIXED: return 4;
        default: return 0;
    }
}

static GLenum capability(unsigned slot) {
    if(slot==Position) return GL_VERTEX_ARRAY;
    if(slot==Color) return GL_COLOR_ARRAY;
    if(slot==Normal) return GL_NORMAL_ARRAY;
    return GL_TEXTURE_COORD_ARRAY;
}

static void setPointer(unsigned slot, const Attribute &attr, const void *ptr) {
    switch(slot) {
        case Position: glVertexPointer(attr.count,attr.type,attr.stride,ptr); break;
        case Color: glColorPointer(attr.count,attr.type,attr.stride,ptr); break;
        case Normal: glNormalPointer(attr.type,attr.stride,ptr); break;
        default: glTexCoordPointer(attr.count,attr.type,attr.stride,ptr); break;
    }
}

struct State {
    Matrices matrices;
    unsigned checkMode=0; // 0 per step, 1 per guest call, 2 group selected calls
    bool pending=false;
    std::string error;
    GLenum gl_error=GL_NO_ERROR;
    std::array<bool,32> texture{};
    std::unordered_map<GLenum,bool> toggled;
    unsigned failures=0;
    unsigned unit=0, client=0;
    std::array<GLuint,32> bound{};
    std::array<bool,32> known{};
    unsigned screenW=800,screenH=480;
    double sx=1,sy=1;
    unsigned skipped=0;
    bool filter=false;
    float anisotropy=1.f;
    bool mipSeen=false;
    std::vector<unsigned char> labels;
    WideHud hud;
    DialogueSlide dialogue;
    std::vector<float> nameVertices;
    std::array<Attribute,UV+32> attributes{};
    GLuint array=0, elements=0;
    unsigned pack=4, unpack=4;
    // The index range must be checked before the driver can fetch client vertices.
    std::unordered_map<GLuint,std::vector<uint8_t>> buffers;
};
static thread_local State state;
static constexpr size_t stripBytes=64*12*4;
extern "C" void sand_labels(const unsigned char *data,size_t count) {
    if(count==7*stripBytes) state.labels.assign(data,data+count);
}
static void localizePortraits(const unsigned char *rgba) {
    // Match the decoded HD 3.4.2 HUD, leaving SWF timeline identifiers intact.
    auto pixel=[&](unsigned x,unsigned y) {
        uint32_t v;
        std::memcpy(&v,rgba+(1024*y+x)*4,4);
        return v;
    };
    if(pixel(126,447)!=0xff253554 || pixel(42,518)!=0xff515c9e ||
       pixel(172,548)!=0xff1b294e || pixel(72,24)!=0xd8092067) return;
    constexpr unsigned origin[][2]={{5,486},{81,488},{156,489},{230,494},{0,563},{62,568},{143,572}};
    for(unsigned i=0;i<7;i++)
        glTexSubImage2D(GL_TEXTURE_2D,0,origin[i][0],origin[i][1],64,12,
                        GL_RGBA,GL_UNSIGNED_BYTE,state.labels.data()+i*stripBytes);
    __android_log_print(ANDROID_LOG_INFO,"SandEngine","Localized portrait captions");
}

extern "C" float sand_anisotropy(bool request) {
    if(!request) return 1.f;
    auto ext=reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    if(!ext || (" "+std::string(ext)+" ").find(" GL_EXT_texture_filter_anisotropic ")==std::string::npos)
        return 1.f;
    GLfloat limit=1.f;
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT,&limit);
    if(glGetError()==GL_NO_ERROR && limit>=2.f) state.anisotropy=std::min(limit,4.f);
    return state.anisotropy;
}
// Variable-length lists (e.g. compressed formats) are deliberately excluded.
static unsigned stateWidth(GLenum key) {
    switch(key) {
        case GL_MODELVIEW_MATRIX: case GL_PROJECTION_MATRIX: case GL_TEXTURE_MATRIX: return 16;
        case GL_VIEWPORT: case GL_SCISSOR_BOX: case GL_COLOR_CLEAR_VALUE:
        case GL_CURRENT_COLOR: case GL_FOG_COLOR: case GL_COLOR_WRITEMASK: return 4;
        case GL_CURRENT_NORMAL: return 3;
        case GL_DEPTH_RANGE: case GL_MAX_VIEWPORT_DIMS: case GL_ALIASED_POINT_SIZE_RANGE:
        case GL_ALIASED_LINE_WIDTH_RANGE: return 2;
        case GL_MAX_TEXTURE_SIZE: case GL_MAX_TEXTURE_UNITS: case GL_MAX_LIGHTS:
        case GL_PACK_ALIGNMENT: case GL_UNPACK_ALIGNMENT: case GL_TEXTURE_BINDING_2D:
        case GL_FRAMEBUFFER_BINDING_OES: case GL_RENDERBUFFER_BINDING_OES:
        case GL_MATRIX_MODE: case GL_DEPTH_WRITEMASK: case GL_DEPTH_FUNC:
        case GL_DEPTH_BITS: case GL_STENCIL_BITS: case GL_LINE_WIDTH: case GL_POINT_SIZE:
        case GL_BLEND_SRC: case GL_BLEND_DST: case GL_ALPHA_TEST_REF: return 1;
        default: return 0;
    }
}
#ifdef SAND_BENCH
extern "C" size_t sand_check_begin();
extern "C" void sand_check_end(size_t previous);
#endif
static GLenum driverError() {
#ifdef SAND_BENCH
    size_t previous=sand_check_begin();
    GLenum result=glGetError();
    sand_check_end(previous);
    return result;
#else
    return glGetError();
#endif
}

static void checkDraw(const char *stage,unsigned slot=0) {
    // In compact mode sand_gl still checks the completed guest draw. Do not
    // synchronize with gfxstream for each internal attribute setup and reset.
    if(state.checkMode) return;
    GLenum err=driverError();
    if(err && state.error.empty()) {
        char text[112];
        snprintf(text,sizeof text,"%s slot %u GL 0x%x",stage,slot,err);
        state.error=text;
        state.gl_error=err;
    }
}
extern "C" int sand_hud_touch(int event) {return state.hud.touch(event,state.screenW,state.screenH);}
extern "C" void sand_hud_present(bool ok) {state.hud.present(ok);state.dialogue={};}
extern "C" void sand_meter(uint32_t caller,uint32_t width,uint32_t fraction) {
    if(state.screenW>854)
        state.hud.observe(caller,std::bit_cast<float>(width),std::bit_cast<float>(fraction));
}
extern "C" void reset_bridge() { state={}; }
extern "C" void sand_screen(unsigned w,unsigned h,unsigned pw,unsigned ph) {
    state.screenW=w;state.screenH=h;
    state.sx=double(pw)/w;
    state.sy=double(ph)/h;
}
template<class T> static void logicalRect(GLenum key,T *v) {
    if(key!=GL_VIEWPORT && key!=GL_SCISSOR_BOX) return;
    for(int i=0;i<4;++i) v[i]=T(std::round(v[i]/(i%2 ? state.sy : state.sx)));
}
extern "C" unsigned sand_filtered(bool enable) {
    unsigned n=state.skipped;
    state.skipped=0;
    state.filter=enable;
    return n;
}
extern "C" void sand_flush_checks() {
    if(!state.pending) return;
    state.pending=false;
    GLenum err=driverError();
    if(!err) return;
    // Retain the first error for the guest. Diagnose subsequent calls strictly.
    state.checkMode=0;
    if(!state.gl_error) state.gl_error=err;
    if(state.error.empty()) {
        char text[80];
        snprintf(text,sizeof text,"grouped GL 0x%x",err);
        state.error=text;
    }
    if(state.failures++<16)
        __android_log_print(ANDROID_LOG_WARN,"SandEngine","grouped err=%x",err);
}
extern "C" void sand_check_mode(unsigned mode) {
    sand_flush_checks();
    state.checkMode=mode;
}
// A grouped flush already polls the driver and retains any guest error.
extern "C" GLenum sand_present_check() {
    if(!state.pending) return driverError();
    sand_flush_checks();
    return GL_NO_ERROR;
}
extern "C" const char *bridge_error() {
    sand_flush_checks();
    return state.error.c_str();
}

// Only the error query moves. All GL commands still execute in order. Keep
// immediate checks for resource changes, unrecognised caps, and stack edges.
static bool canGroup(std::string_view name,const uint32_t *a) {
    // Keep unknown texture units on the immediate driver error path.
    if(name=="glActiveTexture")
        return a[0]==GL_TEXTURE0 || a[0]==GL_TEXTURE1;
    if(name=="glMatrixMode")
        return a[0]==GL_MODELVIEW || a[0]==GL_PROJECTION || a[0]==GL_TEXTURE;
    if(name=="glPushMatrix")
        return state.matrices.current(state.unit).saved.empty();
    if(name=="glPopMatrix")
        return !state.matrices.current(state.unit).saved.empty();
    if(name=="glEnable" || name=="glDisable") {
        switch(a[0]) {
            case GL_ALPHA_TEST: case GL_BLEND: case GL_CULL_FACE: case GL_DEPTH_TEST:
            case GL_LIGHTING: case GL_LIGHT0: case GL_TEXTURE_2D: case GL_FOG: case GL_SCISSOR_TEST:
            case GL_DITHER: case GL_COLOR_MATERIAL: case GL_STENCIL_TEST:
            case GL_POLYGON_OFFSET_FILL: case GL_NORMALIZE: return true;
            default: return false;
        }
    }
    return name=="glLoadIdentity" || name=="glLoadMatrixf" || name=="glMultMatrixf" ||
           name=="glTranslatef" || name=="glTranslatex" || name=="glScalef" ||
           name=="glRotatef" || name=="glRotatex" || name=="glColor4ub" ||
           name=="glDrawElements" || name=="glDrawArrays" || name=="glBindTexture" ||
           name=="glDepthMask" || name=="glDepthFunc" || name=="glColorMask" ||
           name=="glBlendFunc" || name=="glAlphaFunc" || name=="glDepthRangef" ||
           name=="glMaterialfv" || name=="glLightf" || name=="glLightfv" ||
           name=="glLightModelfv" || name=="glTexEnvi" || name=="glShadeModel" ||
           name=="glPointSize" || name=="glLineWidth" || name=="glClearDepthf" ||
           name=="glClear" || name=="glViewport" || name=="glPolygonOffset" ||
           name=="glCullFace" || name=="glClearColor";
}

static uint32_t dispatch(std::string_view name,uint8_t *mem,size_t size,const uint32_t *a) {
    auto f=[&](int i){return std::bit_cast<float>(a[i]);};
    auto valid=[&](uint32_t p,size_t bytes){return p && p<size && bytes<=size-p;};
    auto fail=[&](){
        if(state.failures++<16) __android_log_print(ANDROID_LOG_WARN,"SandEngine",
            "%.*s unsupported (%x,%x,%x,%x)",int(name.size()),name.data(),a[0],a[1],a[2],a[3]);
        if(state.error.empty()) {
            char detail[128];
            snprintf(detail,sizeof detail," unsupported (%x,%x,%x,%x)",a[0],a[1],a[2],a[3]);
            state.error=std::string(name)+detail;
        }
        return 0u;
    };
    auto word=[&](uint32_t p,uint32_t value){
        if(!valid(p,4)) return fail();
        std::memcpy(mem+p,&value,4);
        return 0u;
    };
    if(name=="glBindBuffer") {
        if(a[0]!=GL_ARRAY_BUFFER && a[0]!=GL_ELEMENT_ARRAY_BUFFER) return fail();
        glBindBuffer(a[0],a[1]);
        (a[0]==GL_ARRAY_BUFFER ? state.array : state.elements)=a[1];
        return 0;
    }
    if(name=="glGetIntegerv") {
        // The lab exercises two fixed-function texture units. API 37 gfxstream
        // rejects this ES 1 query even though both client units are usable.
        if(a[0]==GL_MAX_TEXTURE_UNITS) return word(a[1],2);
        if(a[0]==GL_MAX_LIGHTS) return word(a[1],8);
        if(a[0]==GL_ARRAY_BUFFER_BINDING) return word(a[1],state.array);
        if(a[0]==GL_ELEMENT_ARRAY_BUFFER_BINDING) return word(a[1],state.elements);
        if(a[0]==GL_ACTIVE_TEXTURE) return word(a[1],GL_TEXTURE0+state.unit);
        if(a[0]==GL_CLIENT_ACTIVE_TEXTURE) return word(a[1],GL_TEXTURE0+state.client);
        if(a[0]==GL_VERTEX_ARRAY_BUFFER_BINDING) return word(a[1],state.attributes[Position].buffer);
        if(a[0]==GL_COLOR_ARRAY_BUFFER_BINDING) return word(a[1],state.attributes[Color].buffer);
        if(a[0]==GL_NORMAL_ARRAY_BUFFER_BINDING) return word(a[1],state.attributes[Normal].buffer);
        if(a[0]==GL_TEXTURE_COORD_ARRAY_BUFFER_BINDING) return word(a[1],state.attributes[UV+state.client].buffer);
        const auto &pos=state.attributes[Position],&color=state.attributes[Color],
                   &normal=state.attributes[Normal],&uv=state.attributes[UV+state.client];
        switch(a[0]) {
            case GL_VERTEX_ARRAY_SIZE: return word(a[1],pos.count ? pos.count : 4);
            case GL_VERTEX_ARRAY_TYPE: return word(a[1],pos.type ? pos.type : GL_FLOAT);
            case GL_VERTEX_ARRAY_STRIDE: return word(a[1],pos.stride);
            case GL_COLOR_ARRAY_SIZE: return word(a[1],color.count ? color.count : 4);
            case GL_COLOR_ARRAY_TYPE: return word(a[1],color.type ? color.type : GL_FLOAT);
            case GL_COLOR_ARRAY_STRIDE: return word(a[1],color.stride);
            case GL_NORMAL_ARRAY_TYPE: return word(a[1],normal.type ? normal.type : GL_FLOAT);
            case GL_NORMAL_ARRAY_STRIDE: return word(a[1],normal.stride);
            case GL_TEXTURE_COORD_ARRAY_SIZE: return word(a[1],uv.count ? uv.count : 4);
            case GL_TEXTURE_COORD_ARRAY_TYPE: return word(a[1],uv.type ? uv.type : GL_FLOAT);
            case GL_TEXTURE_COORD_ARRAY_STRIDE: return word(a[1],uv.stride);
        }
        unsigned n=stateWidth(a[0]);
        if(!n || !valid(a[1],n*sizeof(GLint))) return fail();
        GLint values[16]={};
        glGetIntegerv(a[0],values);
        logicalRect(a[0],values);
        std::memcpy(mem+a[1],values,n*sizeof(GLint));
        return 0;
    }
    if(name=="glGetFloatv") {
        unsigned n=stateWidth(a[0]);
        if(!n || !valid(a[1],n*sizeof(GLfloat))) return fail();
        GLfloat values[16]={};
        if(n==16) {
            const auto &matrix=state.matrices.get(a[0],state.unit);
            std::memcpy(values,matrix.data(),sizeof(values));
        } else glGetFloatv(a[0],values);
        logicalRect(a[0],values);
        std::memcpy(mem+a[1],values,n*sizeof(GLfloat));
        return 0;
    }
    if(name=="glBufferData" || name=="glBufferSubData") {
        if(a[0]!=GL_ARRAY_BUFFER && a[0]!=GL_ELEMENT_ARRAY_BUFFER) return fail();
        GLuint id=a[0]==GL_ARRAY_BUFFER ? state.array : state.elements;
        if(!id) return fail();
        auto &bytes=state.buffers[id];
        if(name=="glBufferData") {
            if(a[1]>64u*1024*1024 || (a[2] && !valid(a[2],a[1]))) return fail();
            bytes.assign(a[1],0);
            if(a[2] && a[1]) std::memcpy(bytes.data(),mem+a[2],a[1]);
            glBufferData(a[0],a[1],bytes.data(),a[3]);
        } else {
            if(a[1]>bytes.size() || a[2]>bytes.size()-a[1] || !valid(a[3],a[2])) return fail();
            if(a[2]) std::memcpy(bytes.data()+a[1],mem+a[3],a[2]);
            glBufferSubData(a[0],a[1],a[2],mem+a[3]);
        }
        return 0;
    }
    if(name=="glDeleteBuffers") {
        if(a[0]>4096 || a[1]%4 || !valid(a[1],4*a[0])) return fail();
        auto ids=reinterpret_cast<const GLuint*>(mem+a[1]);
        // Explicitly detach first. On API 37 gfxstream, deleting a bound
        // element buffer left the next client-memory draw using a stale binding.
        for(unsigned i=0;i<a[0];++i) {
            if(!ids[i]) continue;
            state.buffers.erase(ids[i]);
            if(state.array==ids[i]) {
                glBindBuffer(GL_ARRAY_BUFFER,0);
                state.array=0;
            }
            if(state.elements==ids[i]) {
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
                state.elements=0;
            }
            for(auto &attr:state.attributes) if(attr.buffer==ids[i]) attr={};
        }
        glDeleteBuffers(a[0],ids);
        return 0;
    }
    if(name=="glIsEnabled" || name=="glGetBooleanv") {
        for(unsigned slot:{unsigned(Position),unsigned(Color),unsigned(Normal),UV+state.client}) {
            if(a[0]!=capability(slot)) continue;
            bool enabled=state.attributes[slot].enabled;
            if(name=="glIsEnabled") return enabled;
            if(!valid(a[1],1)) return fail();
            mem[a[1]]=enabled;
            return 0;
        }
    }
    if(name=="glIsEnabled") {
        if(a[0]==GL_TEXTURE_2D) return state.texture[state.unit];
        if(auto it=state.toggled.find(a[0]);it!=state.toggled.end()) return it->second;
        return glIsEnabled(a[0]);
    }
    if(name=="glCheckFramebufferStatusOES") return glCheckFramebufferStatusOES(a[0]);
    if(name=="glGetFramebufferAttachmentParameterivOES") {
        GLint result=0;
        glGetFramebufferAttachmentParameterivOES(a[0],a[1],a[2],&result);
        return word(a[3],result);
    }
    if(name=="glGetPointerv") {
        if(a[0]==GL_VERTEX_ARRAY_POINTER) return word(a[1],state.attributes[Position].offset);
        if(a[0]==GL_COLOR_ARRAY_POINTER) return word(a[1],state.attributes[Color].offset);
        if(a[0]==GL_NORMAL_ARRAY_POINTER) return word(a[1],state.attributes[Normal].offset);
        if(a[0]==GL_TEXTURE_COORD_ARRAY_POINTER) return word(a[1],state.attributes[UV+state.client].offset);
        return fail();
    }
    if(name=="glGetBooleanv" && a[0]==GL_TEXTURE_2D && valid(a[1],1)) {
        // gfxstream rejects this query and glIsEnabled stays false after glEnable.
        mem[a[1]]=state.texture[state.unit];
        return 0;
    }
    if(name=="glGetBooleanv") {
        if(auto it=state.toggled.find(a[0]);it!=state.toggled.end()) {
            if(!valid(a[1],1)) return fail();
            mem[a[1]]=it->second;
            return 0;
        }
        unsigned n=stateWidth(a[0]);
        if(!n || !valid(a[1],n)) return fail();
        GLboolean values[16]={};
        glGetBooleanv(a[0],values);
        std::memcpy(mem+a[1],values,n);
        return 0;
    }
    if(name=="glClientActiveTexture") {
        if(a[0]-GL_TEXTURE0>=state.texture.size()) return fail();
        glClientActiveTexture(a[0]);
        return 0;
    }
    if(name=="glVertexPointer" || name=="glColorPointer" || name=="glNormalPointer" || name=="glTexCoordPointer") {
        unsigned slot=Position;
        if(name=="glColorPointer") slot=Color;
        if(name=="glNormalPointer") slot=Normal;
        if(name=="glTexCoordPointer") slot=UV+state.client;
        unsigned n=slot==Normal ? 3 : a[0];
        const auto *args=a+(slot==Normal ? 0 : 1);
        unsigned type=args[0],stride=args[1],offset=args[2],width=scalarSize(type);
        if(!width || n<2 || n>4 || stride>65536 || stride%width || offset%width) return fail();
        if(slot==Color) {
            if(n!=4 || (type!=GL_UNSIGNED_BYTE && type!=GL_FIXED && type!=GL_FLOAT)) return fail();
        } else if(type==GL_UNSIGNED_BYTE) return fail();
        auto &attr=state.attributes[slot];
        attr={state.array,offset,n,stride,type,attr.enabled};
        return 0;
    }
    if(name=="glEnableClientState" || name=="glDisableClientState") {
        unsigned slot=Position;
        if(a[0]==GL_NORMAL_ARRAY) slot=Normal;
        else if(a[0]==GL_COLOR_ARRAY) slot=Color;
        else if(a[0]==GL_TEXTURE_COORD_ARRAY) slot=UV+state.client;
        else if(a[0]!=GL_VERTEX_ARRAY) return fail();
        state.attributes[slot].enabled=name=="glEnableClientState";
        return 0;
    }
    if(name=="glDrawArrays" || name=="glDrawElements") {
        bool indexed=name=="glDrawElements";
        unsigned count=indexed ? a[1] : a[2];
        if(!count) return 0;
        if(!state.attributes[Position].enabled || a[1]>1000000 || count>1000000) return fail();
        unsigned last=a[1]+count-1;
        const void *indices=nullptr;
        if(indexed) {
            if(a[2]!=GL_UNSIGNED_BYTE && a[2]!=GL_UNSIGNED_SHORT) return fail();
            unsigned step=a[2]==GL_UNSIGNED_BYTE ? 1 : 2;
            if(a[3]%step) return fail();
            const uint8_t *src;
            if(state.elements) {
                const auto &bytes=state.buffers[state.elements];
                if(a[3]>bytes.size() || count*step>bytes.size()-a[3]) return fail();
                src=bytes.data()+a[3];
                indices=reinterpret_cast<const void*>(uintptr_t(a[3]));
            } else {
                if(!valid(a[3],count*step)) return fail();
                indices=src=mem+a[3];
            }
            last=0;
            for(unsigned i=0;i<count;++i,src+=step) {
                unsigned index=src[0];
                if(step==2) index|=unsigned(src[1])<<8;
                last=std::max(last,index);
            }
        }
        // Check every range before changing any driver state.
        const auto &attrs=state.attributes;
        for(const auto &attr:attrs) {
            if(!attr.enabled) continue;
            size_t width=scalarSize(attr.type)*attr.count;
            if(!width) return fail();
            size_t required=(attr.stride ? attr.stride : width)*last+width;
            if(attr.buffer) {
                const auto &bytes=state.buffers[attr.buffer];
                if(attr.offset>bytes.size() || required>bytes.size()-attr.offset) return fail();
            } else if(!valid(attr.offset,required)) return fail();
        }
        // Sandstorm's animated letterbox uses six fixed 854x480 overlay tiles.
        // Match the full vertex layout and adjust a local copy for this draw only.
        GLfloat bars[34][3];
        bool letterbox=false;
        const auto &pos=attrs[Position];
        if(state.screenW>854 && indexed && a[0]==GL_TRIANGLES && count==36 && last==33 &&
           !pos.buffer && pos.type==GL_FLOAT && pos.count==3 && pos.stride==24 &&
           state.matrices.projection.top[15]==1.f) {
            constexpr int xs[]={360,0,854,494,360,0,854,494,494,360,494,360};
            letterbox=true;
            for(unsigned j=0;j<34;++j) {
                std::memcpy(bars[j],mem+pos.offset+j*24,sizeof bars[j]);
                if(j%6>=4) continue;
                if(bars[j][0]!=xs[j/6*2+(j%6)/2] ||
                   (j%2 && bars[j-1][1]-bars[j][1]!=60.f)) {
                    letterbox=false;
                    break;
                }
            }
            if(letterbox) for(unsigned j=0;j<34;++j) {
                bars[j][0]*=state.screenW/854.f;
                if((j>=12 && j<24) || j>=30) bars[j][1]+=int(state.screenH)-480;
            }
        }
        const auto &uv=attrs[UV];
        bool hud=!letterbox && indexed && a[0]==GL_TRIANGLES && count==last+3 &&
            state.screenW>854 && !pos.buffer && pos.type==GL_FLOAT && pos.count==3 && pos.stride==24 &&
            uv.enabled && !uv.buffer && uv.stride==24 && uv.count==2 && uv.type==GL_FLOAT &&
            state.matrices.projection.top[15]==1.f &&
            state.hud.adjust(mem+pos.offset,mem+uv.offset,last+1,state.screenW,state.screenH);
        const auto &color=attrs[Color];
        const bool names=state.screenW>854 && indexed && a[0]==GL_TRIANGLE_STRIP &&
            count==last+1 && !pos.buffer && pos.type==GL_FLOAT && pos.count==3 && pos.stride==12 &&
            color.enabled && !color.buffer && color.type==GL_UNSIGNED_BYTE && color.stride==4 &&
            state.matrices.projection.top[15]==1.f && state.matrices.model.top[12]==-1.f &&
            alignAllyNames(mem+pos.offset,mem+color.offset,count,state.screenW,state.nameVertices,&state.dialogue);
        // Track only within this draw. Never retain guest pointers across draws.
        unsigned bound=state.array,client=state.client;
        auto bind=[&](GLuint b) {
            if(!state.filter || b!=bound) {glBindBuffer(GL_ARRAY_BUFFER,b);bound=b;}
        };
        auto selectClient=[&](unsigned u) {
            if(!state.filter || u!=client) {glClientActiveTexture(GL_TEXTURE0+u);client=u;}
        };
        for(unsigned slot=0;slot<attrs.size();++slot) {
            const auto &attr=attrs[slot];
            if(!attr.enabled) continue;
            if(slot>=UV) selectClient(slot-UV);
            bind(attr.buffer);
            glEnableClientState(capability(slot));
            const void *pointer;
            if(!attr.buffer) pointer=mem+attr.offset;
            else pointer=reinterpret_cast<const void*>(uintptr_t(attr.offset));
            if(slot==Position && letterbox) glVertexPointer(3,GL_FLOAT,0,bars);
            else if(hud && slot==Position) glVertexPointer(3,GL_FLOAT,0,state.hud.vertices.data());
            else if(hud && slot==UV) glTexCoordPointer(2,GL_FLOAT,0,state.hud.tex.data());
            else if(slot==Position && names) glVertexPointer(3,GL_FLOAT,0,state.nameVertices.data());
            else setPointer(slot,attr,pointer);
            checkDraw("setup",slot);
        }
        bind(state.array);
        const auto &projection=state.matrices.projection.top;
        const bool wide=projection[15]==0.f && state.sx>state.sy;
        if(wide) {
            auto adjusted=projection;
            for(int i=0;i<16;i+=4) adjusted[i]*=state.sy/state.sx;
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(adjusted.data());
        }
        if(indexed) glDrawElements(a[0],count,a[2],indices);
        else glDrawArrays(a[0],a[1],count);
        if(wide) {
            glLoadMatrixf(projection.data());
            glMatrixMode(state.matrices.mode);
        }
        if(hud && state.hud.ammoBase>=0) {
            state.hud.fillAmmo();
            glDrawArrays(GL_TRIANGLE_STRIP,state.hud.ammoBase,4);
        }
        if(hud) for(auto &meter:state.hud.meters) {
            if(meter.base<0 || meter.pixels<=0) continue;
            state.hud.fillMeter(meter);
            glDrawArrays(GL_TRIANGLE_STRIP,meter.base,4);
        }
        checkDraw("draw");
        bind(0);
        for(unsigned slot=0;slot<attrs.size();++slot) {
            if(!attrs[slot].enabled) continue;
            if(slot>=UV) selectClient(slot-UV);
            glDisableClientState(capability(slot));
            setPointer(slot,attrs[slot],nullptr);
            checkDraw("clear",slot);
        }
        selectClient(state.client);
        if(state.array) bind(state.array);
        return 0;
    }
    if(name=="glLoadMatrixf" || name=="glMultMatrixf" || name=="glLightfv" ||
       name=="glLightModelfv" || name=="glMaterialfv" || name=="glTexEnvfv" ||
       name=="glFogfv" || name=="glClipPlanef") {
        unsigned arg=2, n=4;
        if(name=="glLoadMatrixf" || name=="glMultMatrixf") {arg=0; n=16;}
        else if(name=="glLightModelfv") {arg=1; n=a[0]==GL_LIGHT_MODEL_AMBIENT ? 4 : 1;}
        else if(name=="glFogfv") {arg=1; n=a[0]==GL_FOG_COLOR ? 4 : 1;}
        else if(name=="glClipPlanef") arg=1;
        else if(name=="glMaterialfv" && a[1]==GL_SHININESS) n=1;
        else if(name=="glTexEnvfv" && a[1]!=GL_TEXTURE_ENV_COLOR) n=1;
        else if(name=="glLightfv") {
            switch(a[1]) {
                case GL_POSITION: case GL_DIFFUSE: case GL_AMBIENT: case GL_SPECULAR: break;
                case GL_SPOT_DIRECTION: n=3; break;
                default: n=1;
            }
        }
        GLfloat values[16]={};
        if(!valid(a[arg],n*sizeof(float))) return fail();
        std::memcpy(values,mem+a[arg],n*sizeof(float));
        // The old renderer can send light intensities above one. Keep
        // positions, directions, attenuation and material values intact.
        if((name=="glLightfv" && (a[1]==GL_AMBIENT || a[1]==GL_DIFFUSE || a[1]==GL_SPECULAR)) ||
           (name=="glLightModelfv" && a[0]==GL_LIGHT_MODEL_AMBIENT)) {
            for(unsigned i=0;i<3;++i) values[i]=std::clamp(values[i],0.f,1.f);
        }
        if(name=="glLoadMatrixf") glLoadMatrixf(values);
        else if(name=="glMultMatrixf") glMultMatrixf(values);
        else if(name=="glLightfv") glLightfv(a[0],a[1],values);
        else if(name=="glLightModelfv") glLightModelfv(a[0],values);
        else if(name=="glMaterialfv") glMaterialfv(a[0],a[1],values);
        else if(name=="glTexEnvfv") glTexEnvfv(a[0],a[1],values);
        else if(name=="glFogfv") glFogfv(a[0],values);
        else glClipPlanef(a[0],values);
        return 0;
    }
    if(name=="glPixelStorei") {
        if(a[0]!=GL_PACK_ALIGNMENT && a[0]!=GL_UNPACK_ALIGNMENT) return fail();
        if(a[1]!=1 && a[1]!=2 && a[1]!=4 && a[1]!=8) return fail();
        glPixelStorei(a[0],a[1]);
        (a[0]==GL_PACK_ALIGNMENT ? state.pack : state.unpack)=a[1];
        return 0;
    }
    if(name=="glTexImage2D" || name=="glReadPixels") {
        bool read=name=="glReadPixels";
        unsigned index=read ? 2 : 3;
        unsigned w=a[index],h=a[index+1],p=a[read ? 6 : 8];
        unsigned format=a[read?4:6],type=a[read?5:7],bytes=0;
        if(format==GL_RGBA && type==GL_UNSIGNED_BYTE) bytes=4;
        else if(!read && format==GL_RGB && type==GL_UNSIGNED_BYTE) bytes=3;
        else if(!read && format==GL_RGB && type==GL_UNSIGNED_SHORT_5_6_5) bytes=2;
        else if(!read && format==GL_RGBA && (type==GL_UNSIGNED_SHORT_4_4_4_4 || type==GL_UNSIGNED_SHORT_5_5_5_1)) bytes=2;
        else if(!read && type==GL_UNSIGNED_BYTE && (format==GL_ALPHA || format==GL_LUMINANCE)) bytes=1;
        else if(!read && type==GL_UNSIGNED_BYTE && format==GL_LUMINANCE_ALPHA) bytes=2;
        if(!bytes || !w || !h || w>8192 || h>8192) return fail();
        unsigned align=read ? state.pack : state.unpack;
        size_t row=size_t(w)*bytes, pitch=(row+align-1)&~size_t(align-1);
        if((p || read) && !valid(p,pitch*(h-1)+row)) return fail();
        if(read) glReadPixels(a[0],a[1],w,h,GL_RGBA,GL_UNSIGNED_BYTE,mem+p);
        else {
            glTexImage2D(a[0],a[1],a[2],w,h,a[5],format,type,p ? mem+p : nullptr);
            if(!state.labels.empty() && w==1024 && h==1024 && a[0]==GL_TEXTURE_2D &&
               a[1]==0 && format==GL_RGBA && type==GL_UNSIGNED_BYTE && p)
                localizePortraits(mem+p);
            // Apply only to textures that actually receive a second mip level.
            if(a[0]==GL_TEXTURE_2D && a[1]==1 && p) {
                if(state.anisotropy>1)
                    glTexParameterf(GL_TEXTURE_2D,GL_TEXTURE_MAX_ANISOTROPY_EXT,state.anisotropy);
                if(!state.mipSeen) __android_log_print(ANDROID_LOG_INFO,"SandEngine","First mip AF=%.1f",state.anisotropy);
                state.mipSeen=true;
            }
        }
        return 0;
    }
#define OBJECTS(suffix) \
    if (name=="glGen" #suffix || name=="glDelete" #suffix) { \
        if(a[0]>65536 || a[1]%4 || !valid(a[1],4*a[0])) return fail(); \
        auto p=reinterpret_cast<GLuint*>(mem+a[1]); \
        if(name=="glGen" #suffix) glGen##suffix(a[0],p); else glDelete##suffix(a[0],p); \
        return 0; \
    }
    if(name=="glGenBuffers" && a[0]<=4096 && a[1]%4==0 && valid(a[1],4*a[0])) {
        glGenBuffers(a[0],reinterpret_cast<GLuint*>(mem+a[1]));
        return 0;
    }
    OBJECTS(Textures)
    OBJECTS(FramebuffersOES)
    OBJECTS(RenderbuffersOES)
#undef OBJECTS
#define CALL(fn,...) if(name==#fn) { fn(__VA_ARGS__); return 0; }
    CALL(glLoadIdentity)
    CALL(glFlush)
    CALL(glPopMatrix)
    CALL(glPushMatrix)
    CALL(glActiveTexture,a[0])
    CALL(glAlphaFunc,a[0],f(1))
    CALL(glBindTexture,a[0],a[1])
    CALL(glBindFramebufferOES,a[0],a[1])
    CALL(glBindRenderbufferOES,a[0],a[1])
    CALL(glFramebufferTexture2DOES,a[0],a[1],a[2],a[3],a[4])
    CALL(glFramebufferRenderbufferOES,a[0],a[1],a[2],a[3])
    CALL(glRenderbufferStorageOES,a[0],a[1],a[2],a[3])
    CALL(glBlendFunc,a[0],a[1])
    CALL(glClear,a[0])
    CALL(glClearColor,f(0),f(1),f(2),f(3))
    CALL(glClearDepthf,f(0))
    CALL(glColor4f,f(0),f(1),f(2),f(3))
    CALL(glColor4ub,a[0],a[1],a[2],a[3])
    CALL(glColor4x,a[0],a[1],a[2],a[3])
    CALL(glColorMask,a[0],a[1],a[2],a[3])
    CALL(glCopyTexImage2D,a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7])
    CALL(glCullFace,a[0])
    CALL(glDepthFunc,a[0])
    CALL(glDepthMask,a[0])
    CALL(glDepthRangef,f(0),f(1))
    CALL(glDisable,a[0])
    CALL(glEnable,a[0])
    CALL(glFogf,a[0],f(1))
    CALL(glFrontFace,a[0])
    CALL(glFrustumx,a[0],a[1],a[2],a[3],a[4],a[5])
    CALL(glHint,a[0],a[1])
    CALL(glLightf,a[0],a[1],f(2))
    CALL(glLineWidth,f(0))
    CALL(glMaterialf,a[0],a[1],f(2))
    CALL(glMatrixMode,a[0])
    CALL(glNormal3f,f(0),f(1),f(2))
    CALL(glOrthox,a[0],a[1],a[2],a[3],a[4],a[5])
    CALL(glPointParameterf,a[0],f(1))
    CALL(glPointSize,f(0))
    CALL(glPolygonOffset,f(0),f(1))
    CALL(glRotatef,f(0),f(1),f(2),f(3))
    CALL(glRotatex,a[0],a[1],a[2],a[3])
    CALL(glScalef,f(0),f(1),f(2))
    if(name=="glScissor" || name=="glViewport") {
        // Scale both edges so adjacent clip rectangles still meet.
        auto edge=[](double value,double scale) {
            return GLint(std::clamp(std::round(value*scale),-1073741823.,1073741823.));
        };
        auto x=rd::gles::project(GLint(a[0]),GLint(a[2]),[&](int64_t v){return edge(v,state.sx);});
        auto y=rd::gles::project(GLint(a[1]),GLint(a[3]),[&](int64_t v){return edge(v,state.sy);});
        GLint l=x.start,b=y.start,w=x.size,h=y.size;
        if(name=="glViewport") glViewport(l,b,w,h);
        else glScissor(l,b,w,h);
        return 0;
    }
    CALL(glShadeModel,a[0])
    CALL(glStencilFunc,a[0],a[1],a[2])
    CALL(glStencilMask,a[0])
    CALL(glStencilOp,a[0],a[1],a[2])
    CALL(glTexEnvf,a[0],a[1],f(2))
    CALL(glTexEnvi,a[0],a[1],a[2])
    CALL(glTexEnvx,a[0],a[1],a[2])
    CALL(glTexParameterf,a[0],a[1],f(2))
    CALL(glTexParameteri,a[0],a[1],a[2])
    CALL(glTranslatef,f(0),f(1),f(2))
    CALL(glTranslatex,a[0],a[1],a[2])

#undef CALL
    return fail();
}

extern "C" uint32_t sand_gl(const char *key,size_t length,uint8_t *mem,size_t size,const uint32_t *a) {
    std::string_view name(key,length);
#ifdef RD_GLES_STATS
    rd::gles::Call measurement{name};
#endif
    const bool metadata=state.checkMode && (name=="glVertexPointer" || name=="glColorPointer" ||
                         name=="glNormalPointer" || name=="glTexCoordPointer" ||
                         name=="glEnableClientState" || name=="glDisableClientState" ||
                         name=="glGetPointerv");
    if(metadata) return dispatch(name,mem,size,a);
    const bool group=state.checkMode==2 && canGroup(name,a);
    if(name=="glDeleteTextures") state.known.fill(false);
    if(group && state.filter) {
        bool same=false;
        if(name=="glMatrixMode") same=state.matrices.mode==a[0];
        else if(name=="glBindTexture" && a[0]==GL_TEXTURE_2D)
            same=state.known[state.unit] && state.bound[state.unit]==a[1];
        else if(name=="glEnable" || name=="glDisable") {
            const bool enabled=name=="glEnable";
            if(a[0]==GL_TEXTURE_2D) same=state.texture[state.unit]==enabled;
            else if(auto it=state.toggled.find(a[0]);it!=state.toggled.end()) same=it->second==enabled;
        }
        if(same) {state.skipped++; return 0;}
    }
    if(!group) sand_flush_checks();
    if(name=="glGetError") {
        GLenum previous=state.gl_error;
        state.gl_error=GL_NO_ERROR;
        return previous;
    }
    const unsigned before=state.failures;
    auto result=dispatch(name,mem,size,a);
    if(group) state.pending=true;
    GLenum err=group ? GL_NO_ERROR : driverError();
    if(err && state.failures++<16) __android_log_print(ANDROID_LOG_WARN,"SandEngine",
        "%.*s err=%x arg=%x",int(length),key,err,a[0]);
    if(!err && before==state.failures) {
        if(name=="glBindTexture" && a[0]==GL_TEXTURE_2D) {
            state.bound[state.unit]=a[1];
            state.known[state.unit]=true;
        }
        state.matrices.update(name,a,state.unit,mem);
        if(name=="glClientActiveTexture") state.client=a[0]-GL_TEXTURE0;
        if(name=="glActiveTexture" && a[0]-GL_TEXTURE0<state.texture.size()) state.unit=a[0]-GL_TEXTURE0;
        if(name=="glEnable" || name=="glDisable") {
            if(a[0]==GL_TEXTURE_2D) state.texture[state.unit]=(name=="glEnable");
            else state.toggled[a[0]]=(name=="glEnable");
        }
    }
    if(err && !state.gl_error) {
        state.gl_error=err;
        char text[128];
        snprintf(text,sizeof text,"%.*s GL 0x%x (%x,%x,%x,%x)",int(length),key,err,a[0],a[1],a[2],a[3]);
        if(state.error.empty()) state.error=text;
    }
    return result;
}
