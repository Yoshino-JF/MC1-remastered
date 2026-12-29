#include <GlesBackend.h>
#include "../bridge/surface.h"
#include <GLES/gl.h>
#include <jni.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <cstdio>
#include <cstdint>
#include <vector>

extern "C" int sand_hud_touch(int);
extern "C" void sand_hud_present(bool);
extern "C" void reset_bridge();
extern "C" void sand_screen(unsigned,unsigned,unsigned,unsigned);
extern "C" void sand_flush_checks();
extern "C" GLenum sand_present_check();
extern "C" float sand_anisotropy(bool);
extern "C" void sand_labels(const unsigned char*,size_t);
extern "C" const char *bridge_error();
struct Archive {
    JNIEnv *env;
    jobject engine;
    jmethodID read;
    jmethodID poll;
    jmethodID sound;
    jfieldID stop;
    jfieldID surfaceLost;
    Surface *surface;
    jmethodID next,report;
};
extern "C" int engine_next(Archive *c) {
    return c->env->CallIntMethod(c->engine,c->next);
}
extern "C" void engine_report(Archive *c,const char *line) {
    auto s=c->env->NewStringUTF(line);
    if(s) {
        c->env->CallVoidMethod(c->engine,c->report,s);
        c->env->DeleteLocalRef(s);
    }
}
extern "C" void engine_run(Archive*,const uint8_t*,size_t,bool,unsigned,unsigned,const char*,char*,size_t);
extern "C" int engine_poll(Archive *ctx) {
    int event=ctx->env->CallIntMethod(ctx->engine,ctx->poll,reinterpret_cast<jlong>(ctx->surface));
    return ctx->env->ExceptionCheck() ? -1 : (event>0 ? sand_hud_touch(event) : event);
}
extern "C" JNIEXPORT jboolean JNICALL Java_local_sand_engine_Engine_rebindWindow(
        JNIEnv *env,jobject,jlong renderer,jobject target) {
    auto win=ANativeWindow_fromSurface(env,target);
    bool bound=win && reinterpret_cast<Surface*>(renderer)->rebind(win);
    if(win) ANativeWindow_release(win);
    if(bound) __android_log_print(ANDROID_LOG_INFO,"SandEngine","EGL window rebound");
    else __android_log_print(ANDROID_LOG_ERROR,"SandEngine","EGL rebind failed %x",eglGetError());
    return bound ? JNI_TRUE : JNI_FALSE;
}
// A long guest frame may finish after surfaceDestroyed. Return -1 only for
// an application-requested teardown, so Rust can checkpoint and shut down.
extern "C" int engine_present(Archive *ctx) {
#ifdef RD_GLES_STATS
    rd::gles::end("guestFrame");
#endif
    GLenum before=sand_present_check();
    // Serialize only the window handoff and swap with surfaceDestroyed.
    // A guest frame can take seconds, so it must stay outside this lock.
    auto env=ctx->env;
    if(env->MonitorEnter(ctx->engine)!=JNI_OK) return 0;
    bool stop=env->GetBooleanField(ctx->engine,ctx->stop);
    bool lost=env->GetBooleanField(ctx->engine,ctx->surfaceLost);
    bool success=!stop && !lost && rd::gles::present([&]{return eglSwapBuffers(ctx->surface->display,ctx->surface->surface)==EGL_TRUE;});
    sand_hud_present(success);
    env->MonitorExit(ctx->engine);
    if(stop || lost) return before ? 0 : (stop ? -1 : 1);
    EGLint reason=success ? EGL_SUCCESS : eglGetError();
    // Some EGL stacks leave GL_INVALID_OPERATION even after a successful swap.
    GLenum after=glGetError();
    static thread_local unsigned notices=0;
    if((before || after) && notices++<3)
        __android_log_print(ANDROID_LOG_WARN,"SandEngine","present GL before=%x after=%x",before,after);
    if(!success) {
        __android_log_print(ANDROID_LOG_WARN,"SandEngine","swap failed EGL=%x",reason);
        if(!before && (reason==EGL_BAD_SURFACE || reason==EGL_BAD_NATIVE_WINDOW) &&
           ctx->env->GetBooleanField(ctx->engine,ctx->stop)) return -1;
    }
    return success && !before ? 1 : 0;
}

extern "C" void engine_log(const char *message) {
    __android_log_write(ANDROID_LOG_INFO,"SandEngine",message);
}
extern "C" int engine_sound(Archive *ctx,int op,int id,const char *name,float volume,float rate) {
    auto env=ctx->env;
    jstring key=name ? env->NewStringUTF(name) : nullptr;
    int result=env->CallIntMethod(ctx->engine,ctx->sound,op,id,key,volume,rate);
    if(key) env->DeleteLocalRef(key);
    if(env->ExceptionCheck()) {
        env->ExceptionClear();
        engine_log("audio callback failed");
        return 0;
    }
    return result;
}
extern "C" int engine_read(Archive *ctx,const char *name,void *sink,
                            void (*copy)(void*,const uint8_t*,size_t)) {
    JNIEnv *env=ctx->env;
    jstring path=env->NewStringUTF(name);
    if(!path) return -1;
    auto bytes=static_cast<jbyteArray>(env->CallObjectMethod(ctx->engine,ctx->read,path));
    env->DeleteLocalRef(path);
    if(env->ExceptionCheck()) {
        env->ExceptionClear();
        engine_log("JNI asset callback failed");
        return -1;
    }
    if(!bytes) return -1;
    int len=env->GetArrayLength(bytes);
    auto *p=env->GetByteArrayElements(bytes,nullptr);
    if(p) {
        copy(sink,reinterpret_cast<const uint8_t*>(p),len);
        env->ReleaseByteArrayElements(bytes,p,JNI_ABORT);
    }
    env->DeleteLocalRef(bytes);
    return p ? len : -1;
}

extern "C" JNIEXPORT jstring JNICALL Java_local_sand_engine_Engine_runEngine(JNIEnv *env,jobject obj,jbyteArray bytes,jobject target,jboolean diagnostic,jstring saveRoot,jint width,jint height,jboolean msaa,jboolean anisotropic) {
    int size=env->GetArrayLength(bytes);
    if(size!=6965992) return env->NewStringUTF("FAIL image size");
    std::vector<uint8_t> image(size);
    env->GetByteArrayRegion(bytes,0,size,reinterpret_cast<jbyte*>(image.data()));
    if(env->ExceptionCheck()) return nullptr;
    Surface surface;
    auto cls=env->GetObjectClass(obj);
    Archive host{env,obj,env->GetMethodID(cls,"asset","(Ljava/lang/String;)[B"),
                 env->GetMethodID(cls,"poll","(J)I"),
                 env->GetMethodID(cls,"sound","(IILjava/lang/String;FF)I"),
                 env->GetFieldID(cls,"stop","Z"),env->GetFieldID(cls,"surfaceLost","Z"),&surface,
                 env->GetMethodID(cls,"nextFrame","()I"),env->GetMethodID(cls,"report","(Ljava/lang/String;)V")};
    if(!host.read || !host.poll || !host.sound || !host.stop || !host.surfaceLost) return nullptr;
    auto win=ANativeWindow_fromSurface(env,target);
    if(!win) return env->NewStringUTF("FAIL native window");
    int pw=ANativeWindow_getWidth(win),ph=ANativeWindow_getHeight(win);
    bool opened=pw>0 && ph>0 && surface.open(pw,ph,16,win,msaa);
    ANativeWindow_release(win);
    if(!opened) return env->NewStringUTF("FAIL EGL");
    reset_bridge();
    EGLint samples=0;
    eglGetConfigAttrib(surface.display,surface.config,EGL_SAMPLES,&samples);
    float af=sand_anisotropy(anisotropic);
    __android_log_print(ANDROID_LOG_INFO,"SandEngine","quality requested=%d/%d MSAA=%d AF=%.1f",msaa,anisotropic,samples,af);
    auto captions=env->GetMethodID(cls,"portraitLabels","()[B");
    if(!captions) return nullptr;
    auto labels=static_cast<jbyteArray>(env->CallObjectMethod(obj,captions));
    if(env->ExceptionCheck()) return nullptr;
    if(labels) {
        std::vector<unsigned char> data(env->GetArrayLength(labels));
        env->GetByteArrayRegion(labels,0,data.size(),reinterpret_cast<jbyte*>(data.data()));
        if(env->ExceptionCheck()) return nullptr;
        sand_labels(data.data(),data.size());
        env->DeleteLocalRef(labels);
    }
    sand_screen(width,height,pw,ph);
    char result[1024]={};
    auto root=env->GetStringUTFChars(saveRoot,nullptr);
    if(!root) return nullptr;
    engine_run(&host,image.data(),image.size(),diagnostic,width,height,root,result,sizeof result);
    env->ReleaseStringUTFChars(saveRoot,root);
    if(*bridge_error()) {
        __android_log_print(ANDROID_LOG_ERROR,"SandEngine","bridge %s",bridge_error());
        return env->NewStringUTF("FAIL graphics bridge, see log");
    }
    return env->NewStringUTF(result);
}

extern "C" unsigned engine_variation() {
    sand_flush_checks();
    GLint w=0,h=0;
    auto display=eglGetCurrentDisplay();
    auto draw=eglGetCurrentSurface(EGL_DRAW);
    if(!eglQuerySurface(display,draw,EGL_WIDTH,&w) || !eglQuerySurface(display,draw,EGL_HEIGHT,&h) || w<=0 || h<=0) return 0;
    std::vector<uint32_t> pixels(w*h);
    glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    unsigned n=0;
    for(auto pixel:pixels) if((pixel^pixels[0])&0xffffff) ++n;
    return n;
}
