#requires -Version 7.3
param([string]$RetroDroid="$PSScriptRoot/../RetroDroid",[switch]$DesktopOnly,
      [switch]$Engine,[switch]$Jit,[switch]$X64,[string]$X64Sysroot=$env:SAND_X64_SYSROOT,
      [switch]$Bench,[switch]$Phone60,[switch]$Release,
      [string]$Inputs="$PSScriptRoot/../资源/MC1-3.4.2")
if($Release) {
    if($env:SAND_FASTMEM_LAB -eq '1' -or $env:RD_GLES_STATS -eq '1'){throw 'Disable experimental build flags for release'}
    if(!(Test-Path -LiteralPath "$PSScriptRoot/out/lab.jks")){throw 'Missing existing signing key for upgrade'}
    $Phone60=$true
}
if($Phone60) {
    if($Bench -or $DesktopOnly) {throw 'Phone60 is a standalone test variant'}
    $Engine=$true
    $Jit=$true
    $Inputs=(Resolve-Path -LiteralPath $Inputs).Path
}
if($Bench -and !$X64) {throw 'Use -Engine -X64 -Bench for the isolated benchmark'}
if($X64 -and (!$Engine -or $DesktopOnly)) {throw 'Use -Engine -X64 for the emulator build'}
if($Jit -and (!$Engine -or $DesktopOnly)) {throw 'Use -Engine -Jit for the optional backend'}
if($Jit -and $X64 -and !$Bench -and !$Phone60) {throw 'Use -Engine -X64 -Bench -Jit for the isolated JIT experiment'}
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
$project=$PSScriptRoot
$out=[IO.Directory]::CreateDirectory("$project/out").FullName
Push-Location $RetroDroid
try {
    . ./env.ps1
    $rel='out/compat-'+[guid]::NewGuid().ToString('N')
    $d=(New-Item -ItemType Directory $rel).FullName
    Write-Output "Stage $d"
    $env:TEMP=$env:TMP=$d
    & ./native/compat/host/prepare.ps1 $rel
    $src="$d/stage/out/rd-lab/src"
    function Set-StageText($file,$marker,$replacement) {
        $path="$src/$file"
        $old=[IO.File]::ReadAllText($path)
        if ($old.IndexOf($marker) -lt 0 -or $old.IndexOf($marker) -ne $old.LastIndexOf($marker)) {
            throw "RetroDroid source changed at $file ($marker)"
        }
        [IO.File]::WriteAllText($path,$old.Replace($marker,$replacement))
    }
    $marker='pub fn register(r: &mut HashMap<&''static str, HleFn>) {'
    Set-StageText hle/math.rs $marker ($marker + @'
    r.insert("__aeabi_dcmpun",sand_compare);
    r.insert("fmin",sand_min);
    r.insert("fmax",sand_max);
    r.insert("realpath",sand_realpath);
'@)
    Add-Content "$src/hle/math.rs" (Get-Content "$project/bridge/extra.rs" -Raw)
    # The shared core registers its strict scalar helpers after math::register.
    $direct='crate::direct::register(&mut registry);'
    Set-StageText hle/mod.rs $direct ($direct + @'

        registry.insert("__aeabi_f2iz", math::sand_f2iz);
'@)
    Set-StageText hle/gl.rs '    "glFlush",' @'
    "glFlush",
    "glColor4x", "glFrustumx", "glGetBooleanv", "glGetFramebufferAttachmentParameterivOES",
    "glGetPointerv", "glRotatex", "glTexEnvx", "glTranslatex",
'@
    Set-StageText hle/gl.rs '"OpenGL ES 2.0".to_string()' '"OpenGL ES-CM 1.1".to_string()'
    Set-StageText hle/gl.rs '"Imagination Technologies".to_string()' '"RetroDroid".to_string()'
    Set-StageText hle/gl.rs '"PowerVR SGX 540".into()' '"Sand Lab".into()'
    $extensions=[regex]::Match([IO.File]::ReadAllText("$src/hle/gl.rs"),'extensions: "GL_[^"]+"\.into\(\)')
    if(!$extensions.Success){throw 'Missing GL extension profile'}
    Set-StageText hle/gl.rs $extensions.Value 'extensions: "GL_OES_framebuffer_object GL_IMG_texture_compression_pvrtc".into()'
    . ./native/compat/inflate.ps1
    Initialize-InflateSources
    $bin="$PWD/.tools/llvm-mingw-20261215-ucrt-x86_64/bin"
    $env:PATH="$bin;$env:PATH"
    $rust="$PWD/.tools/rust/bin/rustc.exe"
    $target='x86_64-pc-windows-gnu'
    $deps=Build-InflateLibrary $target
    Copy-Item (& "$bin/clang.exe" -print-libgcc-file-name) "$d/libgcc.a"
    Copy-Item "$bin/../x86_64-w64-mingw32/lib/libunwind.a" "$d/libgcc_eh.a"
    Copy-Item "$project/bridge/check.rs" $src
    Add-Content "$src/lib.rs" '#[cfg(windows)] include!("check.rs");'
    $opts=@('--edition=2021','-C','panic=abort','-C','opt-level=1')
    & $rust @opts --target $target -L "native=$d" @deps "$src/lib.rs" -o "$out/check.exe"
    if($Jit) {
        & $rust --edition=2021 --test --target $target -L "native=$d" -C opt-level=2 "native/rd/fast_imports.rs" -o "$d/scalar.exe"
        & "$d/scalar.exe"
    }
    if($Phone60) {
        & $rust --edition=2021 --test --target $target -L "native=$d" "$project/engine/pacing.rs" -o "$d/pacing.exe"
        & "$d/pacing.exe"
        python "$project/audit.py" $Inputs
    }
    if(!$DesktopOnly) { . "$project/android.ps1" }
} finally { Pop-Location }
