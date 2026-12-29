#pragma once
#include <EGL/egl.h>
struct Surface {
    EGLDisplay display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLSurface surface=EGL_NO_SURFACE;
    EGLContext context=EGL_NO_CONTEXT;
    EGLConfig config=nullptr;

    bool open(int width=64,int height=64,int depth=0,EGLNativeWindowType window=nullptr,bool msaa=false) {
        if(!eglInitialize(display,nullptr,nullptr)) return false;
        if(msaa && create(width,height,depth,window,2)) return true;
        if(msaa) {
            if(context) eglDestroyContext(display,context);
            if(surface) eglDestroySurface(display,surface);
            context=EGL_NO_CONTEXT;
            surface=EGL_NO_SURFACE;
            eglGetError();
        }
        return create(width,height,depth,window,0);
    }
    bool create(int width,int height,int depth,EGLNativeWindowType window,int samples) {
        const EGLint cfg[]={EGL_SURFACE_TYPE,window ? EGL_WINDOW_BIT : EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES_BIT,
            EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,depth,
            EGL_SAMPLE_BUFFERS,samples?1:0,EGL_SAMPLES,samples,EGL_NONE};
        EGLint count=0;
        if (!eglChooseConfig(display,cfg,&config,1,&count) || count!=1) return false;
        EGLint actual=0;
        if(samples && (!eglGetConfigAttrib(display,config,EGL_SAMPLES,&actual) || actual>4)) return false;
        const EGLint dims[]={EGL_WIDTH,width,EGL_HEIGHT,height,EGL_NONE};
        const EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,1,EGL_NONE};
        surface=window ? eglCreateWindowSurface(display,config,window,nullptr)
                       : eglCreatePbufferSurface(display,config,dims);
        context=eglCreateContext(display,config,EGL_NO_CONTEXT,version);
        return surface && context && eglMakeCurrent(display,surface,surface,context);
    }
    // Called on the original EGL thread with a replacement Android window.
    // Disconnect the destroyed window first. Android can reuse the native
    // window and reject a second producer. Keep the context across retries.
    bool rebind(EGLNativeWindowType window) {
        if(surface) {
            if(!eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT)) return false;
            if(!eglDestroySurface(display,surface)) return false;
            surface=EGL_NO_SURFACE;
        }
        EGLSurface next=eglCreateWindowSurface(display,config,window,nullptr);
        if(!next) return false;
        if(!eglMakeCurrent(display,next,next,context)) {
            eglDestroySurface(display,next);
            return false;
        }
        surface=next;
        return true;
    }
    ~Surface() {
        eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if(context) eglDestroyContext(display,context);
        if(surface) eglDestroySurface(display,surface);
        eglReleaseThread();
    }
};
