#requires -Version 7.3
# From the MC1 root, pass the Stage path printed by build.ps1 -X64 -Phone60.
param([Parameter(Mandatory)][ValidatePattern('^emulator-\d+$')][string]$Device,
      [Parameter(Mandatory)][string]$Stage,
      [string]$RetroDroid="$PSScriptRoot/../../RetroDroid")
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
$rd=(Resolve-Path $RetroDroid).Path
. "$rd/env.ps1"
$env:TEMP=$env:TMP=(Resolve-Path out).Path
$rust="$rd/.tools/rust/bin/rustc.exe"
$sys="$rd/.tools/rust-std-x86_64-linux-android"
& $rust --sysroot $sys --edition=2021 --crate-type staticlib --target x86_64-linux-android -C panic=abort -C opt-level=3 "$Stage/stage/out/rd-lab/src/fast_imports.rs" -o out/t14-imports.a
$cpu=@("$Stage/compat_cpu.o","$Stage/sand_x64.o","out/t14-imports.a")
foreach($archive in 'src/dynarmic/libdynarmic.a','externals/mcl/src/libmcl.a','externals/fmt/libfmt.a','externals/zydis/libZydis.a','externals/zydis/zycore/libZycore.a') {
    $cpu+=(Resolve-Path "out/dyn-x64/$archive").Path
}
& "$llvm/clang++.exe" "-I$rd/native/compat/host" -DCHECK_METERS -DRD_SHORT_COMPARE "-I$rd/native/rd" --target=x86_64-linux-android29 -std=c++20 -fPIE -pie -O2 -Wall -Werror -static-libstdc++ bridge/gles.cpp tests/hud_replay.cpp @cpu -llog -ldl -landroid -lEGL -lGLESv1_CM -o out/hud-replay
$adb="$rd/.tools/sdk/platform-tools/adb.exe"
$remote='/data/local/tmp/mc1-t14'
& $adb -s $Device shell mkdir -p $remote
& $adb -s $Device push out/hud-replay out/hud.rgba "$remote/"
& $adb -s $Device shell "cd $remote && chmod 755 hud-replay && ./hud-replay"
