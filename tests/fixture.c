#define GL_GLEXT_PROTOTYPES
#include <GLES/gl.h>
#include <GLES/glext.h>
#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdio.h>
#include <jni.h>
#include "material.h"
extern int __aeabi_dcmpun(double, double);
extern int __aeabi_f2iz(float);
#define ONE 65536

// Original, deterministic ARM guest. No game data or native game code.
static unsigned draw(void) {
    const GLubyte *version=glGetString(GL_VERSION);
    if (!version || version[10]!='C' || version[11]!='M' || version[13]!='1') return 10;
    if (fmin(-0.5,3.25)!=-0.5 || fmax(-0.5,3.25)!=3.25 ||
        !__aeabi_dcmpun(NAN,1.0) || __aeabi_dcmpun(-1,2)) return 1;
    // Reproduce the HUD's 0xffc00000 register value without casting NaN in C.
    const union { unsigned bits; float value; } hud = { .bits = 0xffc00000u };
    if (__aeabi_f2iz(hud.value) != 0 || __aeabi_f2iz(NAN) != 0) return 61;
    if (__aeabi_f2iz(INFINITY) != INT_MAX || __aeabi_f2iz(-INFINITY) != INT_MIN ||
        __aeabi_f2iz(0x1p31f) != INT_MAX || __aeabi_f2iz(-0x1.8p31f) != INT_MIN) return 62;
    if (__aeabi_f2iz(-4.75f) != -4 || __aeabi_f2iz(4.75f) != 4 ||
        __aeabi_f2iz(-0.0f) != 0 || __aeabi_f2iz(-0x1p31f) != INT_MIN) return 63;
    char path[4096];
    if (realpath("/sdcard/gameloft/games/sandstorm/",path)!=path ||
        path[31]!='m' || path[32]!=0 || realpath("/../",path)) return 2;
    glViewport(0,0,64,64);
    unsigned states=state_test();
    if(states) return states;
    glClearColor(0,0,1,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustumx(-ONE,ONE,-ONE,ONE,ONE,4*ONE);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatex(0,0,-2*ONE);
    glRotatex(90*ONE,0,0,ONE);
    GLfloat view[16],projection[16];
    glGetFloatv(GL_MODELVIEW_MATRIX,view);
    glGetFloatv(GL_PROJECTION_MATRIX,projection);
    if(view[1]<0.999f || view[4]>-0.999f || view[14]!=-2.f ||
       projection[11]!=-1.f || projection[15]!=0.f || projection[14]>-2.66f ||
       projection[14]<-2.67f) return 47;
    glColor4x(ONE,0,0,ONE);
    glTexEnvx(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
    GLboolean enabled=1;
    glGetBooleanv(GL_TEXTURE_2D,&enabled);
    if (enabled) return 3;
    glEnable(GL_TEXTURE_2D);
    glGetBooleanv(GL_TEXTURE_2D,&enabled);
    glDisable(GL_TEXTURE_2D);
    if (!enabled) return 9;
    const GLfloat tri[]={-1,-1, 1,-1, 0,1};
    glVertexPointer(2,GL_FLOAT,0,tri);
    void *p=0;
    glGetPointerv(GL_VERTEX_ARRAY_POINTER,&p);
    if (p!=tri) return 4;
    glEnableClientState(GL_VERTEX_ARRAY);
    glDrawArrays(GL_TRIANGLES,0,3);
    glDisableClientState(GL_VERTEX_ARRAY);
    GLubyte center[4],corner[4];
    glReadPixels(32,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,center);
    glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,corner);
    if (glGetError()) return 5;
    if (center[0]<245 || center[1]>10 || center[2]>10 || corner[2]<245 || corner[0]>10) return 6;

    // First use guest pointers, then capture a strided VBO and unbind it
    // before drawing. Padding and a leading index expose offset errors.
    const GLubyte indices[]={2,0,1};
    glClear(GL_COLOR_BUFFER_BIT);
    glColor4x(0,ONE,0,ONE);
    glEnableClientState(GL_VERTEX_ARRAY);
    glDrawElements(GL_TRIANGLES,3,GL_UNSIGNED_BYTE,indices);
    glReadPixels(32,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,center);
    if(glGetError() || center[0]>10 || center[1]<245 || center[2]>10) return 11;

    const GLfloat padded[]={9,-1,-1,9,1,-1,9,0,1};
    const GLushort order[]={65535,2,0,1};
    GLuint buffers[2]={0};
    glGenBuffers(2,buffers);
    if(!buffers[0] || !buffers[1] || buffers[0]==buffers[1]) return 12;
    glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);
    glBufferData(GL_ARRAY_BUFFER,sizeof(padded),0,GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER,4,sizeof(padded)-4,padded+1);
    glVertexPointer(2,GL_FLOAT,12,(void*)4);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    GLint capture=0;
    glGetIntegerv(GL_VERTEX_ARRAY_BUFFER_BINDING,&capture);
    if((GLuint)capture!=buffers[0]) return 13;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,sizeof(order),order,GL_STATIC_DRAW);
    glClear(GL_COLOR_BUFFER_BIT);
    glColor4x(ONE,ONE,0,ONE);
    glDrawElements(GL_TRIANGLES,3,GL_UNSIGNED_SHORT,(void*)2);
    glReadPixels(32,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,center);
    glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,corner);
    if(glGetError() || center[0]<245 || center[1]<245 || center[2]>10 || corner[2]<245) return 14;
    glDisableClientState(GL_VERTEX_ARRAY);
    glDeleteBuffers(2,buffers);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING,&capture);
    if(glGetError() || capture!=0) return 15;
    unsigned material=material_test();
    if(material) return material;

    // Minimum PVRTC 2 bpp surface. Verify CPU expansion and FBO attachment.
    // Both endpoints of each block are opaque white. A zero-filled upload must fail.
    const unsigned int blocks[8]={0,0xfffffffe,0,0xfffffffe,0,0xfffffffe,0,0xfffffffe};
    GLuint tex=0,fb=0;
    glGenTextures(1,&tex);
    glBindTexture(GL_TEXTURE_2D,tex);
    glCompressedTexImage2D(GL_TEXTURE_2D,0,0x8C03,16,8,0,sizeof(blocks),blocks);
    glGenFramebuffersOES(1,&fb);
    glBindFramebufferOES(GL_FRAMEBUFFER_OES,fb);
    glFramebufferTexture2DOES(GL_FRAMEBUFFER_OES,GL_COLOR_ATTACHMENT0_OES,GL_TEXTURE_2D,tex,0);
    GLuint depth=0;
    glGenRenderbuffersOES(1,&depth);
    glBindRenderbufferOES(GL_RENDERBUFFER_OES,depth);
    glRenderbufferStorageOES(GL_RENDERBUFFER_OES,GL_DEPTH_COMPONENT16_OES,16,8);
    glFramebufferRenderbufferOES(GL_FRAMEBUFFER_OES,GL_DEPTH_ATTACHMENT_OES,GL_RENDERBUFFER_OES,depth);
    glBindRenderbufferOES(GL_RENDERBUFFER_OES,0);
    if(!depth || glGetError()) return 54;
    GLint id=0;
    glGetFramebufferAttachmentParameterivOES(GL_FRAMEBUFFER_OES,GL_COLOR_ATTACHMENT0_OES,
        GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME_OES,&id);
    if (id!=tex || !tex || !fb || glCheckFramebufferStatusOES(GL_FRAMEBUFFER_OES)!=GL_FRAMEBUFFER_COMPLETE_OES) return 7;
    glReadPixels(8,4,1,1,GL_RGBA,GL_UNSIGNED_BYTE,center);
    glBindFramebufferOES(GL_FRAMEBUFFER_OES,0);
    // One private context per invocation owns the FBO and texture. In API 37
    // gfxstream, explicit FBO deletion crashes in GLClientState::removeFramebuffers.
    if (glGetError() || center[0]<250 || center[1]<250 || center[2]<250 || center[3]<250) return 8;
    return 0;
}

// Private test descriptors return a status, independent of any external APK.
static enum { NEW, ACTIVE, PAUSED, DESTROYED } phase;
static int frames;

static int check_aspect(JNIEnv *env,jclass cls,jint width,jint height,jint expected) {
    jmethodID method=(*env)->GetStaticMethodID(env,cls,"aspect","(II)I");
    if(!method) return 31;
    jint aspect=(*env)->CallStaticIntMethod(env,cls,method,width,height);
    return aspect==expected ? 0 : 32;
}

static jint init(JNIEnv *env,jclass cls,jint keys,jint mode,jint w,jint h,jint lang) {
    if(phase!=NEW || keys!=0 || mode!=1 || w!=800 || h!=480 || lang!=0) return 30;
    phase=ACTIVE;
    return check_aspect(env,cls,w,h,1666);
}
static jint render(JNIEnv *env,jclass cls) {
    if(phase!=ACTIVE) return -1;
    frames++;
    return draw();
}
static jint pause_frame(JNIEnv *env,jclass cls) {
    if(phase!=ACTIVE) return 33;
    phase=PAUSED;
    return 0;
}
static jint resize(JNIEnv *env,jclass cls,jint w,jint h) {
    if(phase!=PAUSED || w!=854 || h!=480) return 34;
    return check_aspect(env,cls,w,h,1779);
}
static jint resume_frame(JNIEnv *env,jclass cls) {
    if(phase!=PAUSED) return 35;
    phase=ACTIVE;
    return 0;
}
static jint destroy(JNIEnv *env,jclass cls) {
    if(phase!=ACTIVE) return 36;
    phase=DESTROYED;
    return frames;
}

JNIEXPORT jint JNI_OnLoad(JavaVM *vm,void *reserved) {
    JNIEnv *env;
    if((*vm)->GetEnv(vm,(void**)&env,JNI_VERSION_1_6)!=JNI_OK) return JNI_ERR;
    jclass cls=(*env)->FindClass(env,"local/sand/lab/Probe");
    JNINativeMethod methods[]={
        {"init","(IIIII)I",(void*)init}, {"render","()I",(void*)render},
        {"pause","()I",(void*)pause_frame}, {"resize","(II)I",(void*)resize},
        {"resume","()I",(void*)resume_frame}, {"destroy","()I",(void*)destroy}
    };
    if(!cls || (*env)->RegisterNatives(env,cls,methods,sizeof(methods)/sizeof(*methods))) return JNI_ERR;
    return JNI_VERSION_1_6;
}
