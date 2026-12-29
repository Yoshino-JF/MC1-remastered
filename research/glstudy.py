from pathlib import Path
import shutil
base=Path.cwd()
lab=base/'out'/'glstudy'
lab.mkdir(exist_ok=True)
for d in ('bridge','engine'):
 shutil.copytree(base/d,lab/d,dirs_exist_ok=True)
def change(src,dest,*pairs):
 s=src.read_text(encoding='utf8')
 for old,new in pairs:
  if old not in s: raise ValueError(old)
  s=s.replace(old,new)
 dest.write_text(s,encoding='utf8')
change(base/'build.ps1',lab/'build.ps1',('\nif($Phone60) {',"""
if(!$Phone60 -or !$X64) {throw 'Use -Phone60 -X64 for the GL lab'}
if($Phone60) {"""),('$project=$PSScriptRoot', '$project="'+base.as_posix()+'"'),('$PSScriptRoot',base.as_posix()),('$project/android.ps1','$project/out/glstudy/android.ps1'))
change(base/'android.ps1',lab/'android.ps1',('local.sand.preview60','local.sand.glstudy'),('MC1-X64-60-T14','MC1-GL-Lab'),('Sand 60 x64','Sand GL Lab'),('$project/bridge/gles.cpp','$project/out/glstudy/bridge/gles.cpp'),('$project/$variant/egl.cpp','$project/out/glstudy/$variant/egl.cpp'),('LiteralPath "$project/$variant"','LiteralPath "$project/out/glstudy/$variant"'))
change(base/'measure.ps1',lab/'measure.ps1',('local.sand.preview60','local.sand.glstudy'),('$PSScriptRoot',base.as_posix()))
def edit(f,*pairs): change(base/f,lab/f,*pairs)
edit('engine/Engine.java',('local.sand.preview60','local.sand.glstudy'),('private volatile boolean memoryFast','private volatile int study;\n    private volatile boolean memoryFast'),('return (tick?1:0)','return (study<<8)|(tick?1:0)'),('if(gate!=null && code==KeyEvent.KEYCODE_F9)', '''if(code==KeyEvent.KEYCODE_F5) {
            if(event.getRepeatCount()==0)study=(study+1)%4;
            return true;
        }
        if(gate!=null && code==KeyEvent.KEYCODE_F9)'''))
edit('engine/egl.cpp',('extern "C" int engine_next','extern "C" void studyNext(unsigned);\nextern "C" int engine_next'),('return c->env->CallIntMethod(c->engine,c->next);','int flags=c->env->CallIntMethod(c->engine,c->next); studyNext(flags>>8);return flags&255;'))
edit('bridge/gles.cpp',('static thread_local State state;', '''static thread_local State state;
#include <chrono>
struct Lab { unsigned mode=0,frames=0,queries=0;uint64_t query=0; };
static thread_local Lab lab;
static uint64_t stamp(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
extern "C" void studyNext(unsigned mode) {
    if(++lab.frames>=120 || mode!=lab.mode){
        double n=lab.frames;
        __android_log_print(ANDROID_LOG_INFO,"SandStudy","mode=%u n=%u queries=%.1f query=%.3f",lab.mode,lab.frames,lab.queries/n,lab.query/n/1e6);
        lab={};lab.mode=mode;
    }
}'''),('    return glGetError();','    auto t=stamp();auto e=glGetError();lab.query+=stamp()-t;++lab.queries;return e;'),
('    const bool group=state.checkMode==2 && canGroup(name,a);','''    const bool texture=name=="glActiveTexture" && (a[0]==GL_TEXTURE0 || a[0]==GL_TEXTURE1);
    const bool light=(name=="glEnable" || name=="glDisable") && a[0]==GL_LIGHT0;
    const bool group=state.checkMode==2 && (texture ? (lab.mode&1) : light ? (lab.mode&2) : canGroup(name,a));'''))

