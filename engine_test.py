"""Run the engine with read-only assets and app-private saves on an emulator."""
import argparse
import base64
from pathlib import Path
import re
import subprocess
import time
from zipfile import ZipFile
from audit import BASE, STEM, SHA, audit

PACKAGE = 'local.sand.engine'
parser = argparse.ArgumentParser()
parser.add_argument('device')
mode=parser.add_mutually_exclusive_group()
mode.add_argument('--interactive',action='store_true')
mode.add_argument('--check-save',action='store_true',help='restart the diagnostic and verify SaveGame.bin')
backend=parser.add_mutually_exclusive_group()
backend.add_argument('--jit',action='store_true')
backend.add_argument('--x64',action='store_true')
backend.add_argument('--bench',action='store_true',help='use isolated interactive x86_64 benchmark')
backend.add_argument('--jit-bench',action='store_true',help='isolated x86_64 JIT diagnostic, or --interactive for F9 switching')
parser.add_argument('--sdk', type=Path, default=BASE.parent/'mc2-android/.tools/sdk')
parser.add_argument('--inputs', type=Path, default=BASE.parent/'资源/MC1-3.4.2')
args = parser.parse_args()
if args.bench:
    if args.check_save:
        parser.error('Run --check-save in the standard diagnostic build')
    PACKAGE='local.sand.bench'
    args.interactive=True
    args.x64=True
elif args.jit_bench:
    PACKAGE='local.sand.jitbench'
    args.x64=True
if not re.fullmatch(r'emulator-[0-9]+', args.device):
    parser.error('Use an emulator serial')


def adb(*cmd, data=None, check=True):
    result = subprocess.run([args.sdk/'platform-tools/adb.exe', '-s', args.device, *cmd],
                            input=data, stdout=subprocess.PIPE, check=check, timeout=90)
    return result.stdout.decode('utf-8', 'replace').strip()


def run():
    print(audit(args.inputs)['link'], flush=True)
    tag='JitBench' if args.jit_bench else 'Bench' if args.bench else 'Jit' if args.jit else 'X64' if args.x64 else ''
    abi='x86_64' if args.x64 else 'arm64-v8a'
    apk=BASE/'out'/f'SandEngine{tag}.apk'
    with ZipFile(apk) as compiled:
        allowed={'AndroidManifest.xml','resources.arsc','classes.dex',f'lib/{abi}/libsand.so'}
        unexpected=[p for p in compiled.namelist() if p not in allowed and not p.startswith('META-INF/')]
        if unexpected or not allowed.issubset(compiled.namelist()):
            raise RuntimeError('Unexpected engine APK contents')
    adb('shell','am','force-stop',PACKAGE)
    print(adb('install', '--no-incremental', '-r', apk), flush=True)
    adb('shell', 'am', 'force-stop', PACKAGE)
    for kind, name in [('apk','source.bin'), ('zip','data.bin')]:
        dest='cache/'+name
        command=('shell','-T','run-as',PACKAGE)
        if adb(*command,'sha256sum',dest,check=False).startswith(SHA[kind]):
            continue
        # Windows adb treats a raw 0x1a as EOF on stdin. Use ASCII transport.
        payload=base64.b64encode((args.inputs/(STEM+'.'+kind)).read_bytes())
        adb(*command,'sh','-c',"'base64 -d > "+dest+"'",data=payload)
        del payload
        if not adb(*command,'sha256sum',dest).startswith(SHA[kind]):
            raise RuntimeError('transfer failed: '+name)
    log=BASE/'out'/('engine'+('-'+tag.lower() if tag else '')+('' if args.interactive else '-diagnostic')+'.log')
    pid,text=launch(log)
    if args.check_save:
        if not ('save committed writes=' in text or 'save load app/SaveGame.bin bytes=339' in text):
            raise RuntimeError(f'No initial save in {log}')
        adb('shell','am','force-stop',PACKAGE)
        second=log.with_suffix('.restart.log')
        next_pid,restored=launch(second)
        if (pid==next_pid or not re.search(r'save profile=diagnostic restored=[1-9]\d* recovered=false',restored)
                or not re.search(r'save load app/SaveGame\.bin bytes=339\b',restored)):
            raise RuntimeError(f'No verified save reload in {second}')
        print('Verified diagnostic SaveGame.bin across processes',pid,next_pid)
    return 0


def launch(log):
    adb('shell','am','start','-W','-n',PACKAGE+'/local.sand.engine.Engine','--ez','diagnostic',str(not args.interactive).lower())
    for _ in range(45):
        pid=adb('shell','pidof',PACKAGE,check=False)
        if pid.isdigit():
            break
        time.sleep(0.2)
    else:
        raise RuntimeError('No engine process')
    print('PID',pid,flush=True)
    deadline=time.monotonic()+100
    while time.monotonic()<deadline:
        text=adb('logcat','-d','--pid='+pid, '-s','SandEngine:I','AndroidRuntime:E','libc:F')
        log.write_text(text.replace('\r',''),encoding='utf-8')
        if 'RESULT ' in text:
            print(text.splitlines()[-1],flush=True)
            if not re.search(r'RESULT [1-9]\d* render calls, [1-9]\d* GL calls, peak nonuniform pixels [1-9]',text):
                raise RuntimeError(f'Failed engine result, see {log}')
            if args.jit_bench and not args.interactive:
                stats=re.search(r'SandEngine:\s+(jit_cache=201326592 jit_used=[1-9]\d* jit_blocks=[1-9]\d* jit_flushes=\d+)',text)
                if not stats or 'start Dynarmic, constructors' not in text:
                    raise RuntimeError(f'No verified 192 MiB x86_64 JIT activity, see {log}')
                print(stats[1],flush=True)
            return pid,text
        if args.interactive and re.search(r'frame [1-7] pixels differing from corner [1-9]',text):
            print('Interactive surface ready')
            return pid,text
        if adb('shell','pidof',PACKAGE,check=False)!=pid:
            raise RuntimeError(f'Engine stopped, see {log}')
        time.sleep(1)
    adb('shell','am','force-stop',PACKAGE)
    raise TimeoutError(f'No engine result, see {log}')


if __name__=='__main__':
    raise SystemExit(run())
