#requires -Version 7.3
# Run from MC1 after verify-meters.ps1 to reuse its x64 Dynarmic and Rust archive.
param([Parameter(Mandatory)][ValidatePattern('^emulator-\d+$')][string]$Device,
      [Parameter(Mandatory)][string]$Mc2Stage,
      [Parameter(Mandatory)][string]$NovaStage,
      [string]$RetroDroid="$PSScriptRoot/../../RetroDroid")
$rd=(Resolve-Path -LiteralPath $RetroDroid -ErrorAction Stop).Path
$adb="$rd/.tools/sdk/platform-tools/adb.exe"
if((Get-Item out/t14-imports.a -ErrorAction Stop).LastWriteTime -lt (Get-Item "$rd/native/rd/fast_imports.rs").LastWriteTime){throw 'Run verify-meters first'}
$ErrorActionPreference='Stop';$PSNativeCommandUseErrorActionPreference=$true
. "$rd/env.ps1";$env:TEMP=$env:TMP=(Resolve-Path out).Path
$mc=$Mc2Stage
$nv="$NovaStage/stage/out/rd-lab/src"
$dyn="$rd/.tools/reference/dynarmic"
$cpu=@('out/t14-imports.a')
foreach($archive in 'src/dynarmic/libdynarmic.a','externals/mcl/src/libmcl.a','externals/fmt/libfmt.a','externals/zydis/libZydis.a','externals/zydis/zycore/libZycore.a') {
    $cpu+=(Resolve-Path "out/dyn-x64/$archive").Path
}
$remote='/data/local/tmp/mc1-t14'
foreach($profile in 'Portable','Memory'){
    $cpp=if($profile -eq 'Portable'){$nv}else{"$mc/cpu"}
    $rs=if($profile -eq 'Portable'){$nv}else{"$mc/src"}
    if(!(Select-String -Path "$rs/bridge.rs" -SimpleMatch 'crate::fast_imports::slot') -or !(Select-String -Path "$cpp/compat_cpu.cpp" -SimpleMatch 'rd_fast_memory(')){throw "missing bindings $profile"}
    if((Get-FileHash "$rs/fast_imports.rs").Hash -ne (Get-FileHash "$rd/native/rd/fast_imports.rs").Hash){throw 'inconsistent rust'}
    & "$llvm/clang++.exe" -DRD_SHORT_COMPARE "-I$rd/native/rd" "-I$dyn/src" "-I$dyn/externals/mcl/include" --target=x86_64-linux-android29 -std=c++20 -fPIE -pie -O2 -static-libstdc++ "$cpp/compat_cpu.cpp" "$rd/tests/native/compat/host/FastImportsTest.cpp" @cpu -llog -ldl -o out/check-imports
    & $adb -s $Device push out/check-imports "$remote/"
    & $adb -s $Device shell "cd $remote && chmod 755 check-imports && ./check-imports $profile"
}
