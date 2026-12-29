#include <EGL/egl.h>
#include <GLES/gl.h>
#include <cstring>
#include <jni.h>
#include <android/asset_manager_jni.h>
#include <cstdio>
#include <cstdint>

// Only valid during the synchronous runTest call on this thread.
struct Host {
    JNIEnv *env;
    jclass cls;
    jmethodID aspect;
    AAssetManager *assets;
};

extern "C" int32_t sand_aspect(Host *host,int32_t w,int32_t h) {
    jint result=host->env->CallStaticIntMethod(host->cls,host->aspect,w,h);
    return host->env->ExceptionCheck() ? -1 : result;
}

extern "C" bool sand_pattern(Host *host,uint8_t *dst,size_t size) {
    AAsset *asset=AAssetManager_open(host->assets,"pattern.rgba",AASSET_MODE_BUFFER);
    if(!asset) return false;
    bool ok=AAsset_getLength64(asset)==static_cast<off64_t>(size) &&
            AAsset_read(asset,dst,size)==static_cast<int>(size);
    AAsset_close(asset);
    return ok;
}

extern "C" uint32_t sand_test(Host*,bool, char*, size_t);
extern "C" void reset_bridge();
extern "C" void sand_check_mode(unsigned mode);
extern "C" unsigned sand_filtered(bool enable);
extern "C" GLenum sand_present_check();
extern "C" const char *bridge_error();
extern "C" uint32_t sand_gl(const char*,size_t,uint8_t*,size_t,const uint32_t*);

// Run only after the positive fixture has passed. Confirm that the guest can
// read a real driver error once, including when the driver query was deferred.
static bool errorRoundTrip(unsigned mode) {
    reset_bridge();
    sand_check_mode(mode);
    uint8_t mem[16]={};
    uint32_t args[12]={};
    auto call=[&](const char *name) {
        return sand_gl(name,std::strlen(name),mem,sizeof mem,args);
    };
    sand_filtered(true);
    args[0]=GL_TEXTURE1;
    call("glActiveTexture");
    args[0]=GL_LIGHT0;
    call("glEnable");
    call("glEnable");
    if(!call("glIsEnabled")) return false;
    call("glDisable");
    if(call("glIsEnabled")) return false;
    args[0]=GL_TEXTURE0;
    call("glActiveTexture");
    if(call("glGetError") || sand_filtered(false)!=(mode==2 ? 1u : 0u)) return false;
    args[0]=0;
    call("glActiveTexture"); // invalid unit must still surface once
    if(call("glGetError")!=GL_INVALID_ENUM || call("glGetError")) return false;
    reset_bridge();
    sand_check_mode(mode);
    call("glDepthFunc"); // zero is not a comparison function
    call("glColor4ub");
    if(sand_present_check()!=GL_NO_ERROR) return false;
    auto first=call("glGetError");
    auto second=call("glGetError");
    return first==GL_INVALID_ENUM && second==GL_NO_ERROR && *bridge_error();
}

#include "../bridge/surface.h"

extern "C" JNIEXPORT jstring JNICALL Java_local_sand_lab_Probe_runTest(JNIEnv *env,jclass cls,jboolean thumb,jobject assets,jint mode) {
    Host host{env,cls,env->GetStaticMethodID(cls,"aspect","(II)I"),AAssetManager_fromJava(env,assets)};
    if(env->ExceptionCheck()) return nullptr;
    if(!host.assets || !host.aspect) return env->NewStringUTF("FAIL host setup");
    Surface test;
    char text[512]={},detail[320]={};
    if(!test.open()) {
        snprintf(text,sizeof text,"EGL failed 0x%x",eglGetError());
    } else {
        reset_bridge();
        sand_check_mode(mode);
        sand_filtered(mode==2);
        auto status=sand_test(&host,thumb,detail,sizeof detail);
        if(env->ExceptionCheck()) return nullptr;
        if (!status && !*bridge_error()) {
            return env->NewStringUTF(errorRoundTrip(mode) ? "PASS" : "FAIL error readback");
        }
        snprintf(text,sizeof text,"FAIL %u %s %s",status,detail,bridge_error());
    }
    return env->NewStringUTF(text);
}
