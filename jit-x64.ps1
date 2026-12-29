# Dot-sourced by android.ps1 inside the disposable RetroDroid stage.
$dyn='.tools/reference/dynarmic'
$build="$project/out/dyn-x64"
& "$cmakeBin/cmake.exe" -S $dyn -B $build -G Ninja "-DCMAKE_MAKE_PROGRAM=$cmakeBin/ninja.exe" `
    "-DCMAKE_TOOLCHAIN_FILE=$env:ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" `
    -DANDROID_ABI=x86_64 -DANDROID_PLATFORM=android-29 -DCMAKE_BUILD_TYPE=Release `
    -DDYNARMIC_FRONTENDS=A32 -DDYNARMIC_TESTS=OFF -DDYNARMIC_USE_BUNDLED_EXTERNALS=ON `
    -DDYNARMIC_WARNINGS_AS_ERRORS=OFF -DDYNARMIC_ENABLE_NO_EXECUTE_SUPPORT=ON "-DBoost_INCLUDE_DIR=$PWD/.tools/boost_1_86_0"
& "$cmakeBin/cmake.exe" --build $build --parallel 6 --target dynarmic

# x64 has one contiguous code cache. Keep the ARM64 live capacity, leaving
# bounded replays and the ARM64 two-bank adapter alone.
Set-StageText compat_cpu.cpp 'std::size_t cacheMiB=valid?16:128;' 'std::size_t cacheMiB=valid?16:192;'
Copy-Item "$dyn/src/dynarmic/backend/x64/a32_interface.cpp" "$src/sand_x64.cpp"
Set-StageText sand_x64.cpp 'namespace Dynarmic::A32 {' @'
extern "C" void sand_cache_event(size_t capacity, size_t remaining, bool cleared);
namespace Dynarmic::A32 {
'@
Set-StageText sand_x64.cpp 'return emitter.Emit(ir_block);' @'
auto emitted = emitter.Emit(ir_block);
        sand_cache_event(conf.code_cache_size, block_of_code.SpaceRemaining(), false);
        return emitted;
'@
Set-StageText sand_x64.cpp 'block_of_code.ClearCache();' @'
block_of_code.ClearCache();
                sand_cache_event(conf.code_cache_size, block_of_code.SpaceRemaining(), true);
'@
$objFlags=@('--target=x86_64-linux-android29','-std=c++20','-O3','-fPIC','-fvisibility=hidden',
    "-I$dyn/src","-I$dyn/externals/mcl/include",'-DDYNARMIC_ENABLE_CPU_FEATURE_DETECTION=1',
    '-DDYNARMIC_ENABLE_NO_EXECUTE_SUPPORT=1','-DNDEBUG','-fbracket-depth=1024')
& "$llvm/clang++.exe" @objFlags -DFMT_USE_USER_DEFINED_LITERALS=1 -DZYCORE_STATIC_BUILD -DZYDIS_STATIC_BUILD `
    "-I$dyn/externals/xbyak" "-I$dyn/externals/zydis/include" "-I$build/externals/zydis" `
    "-I$dyn/externals/zycore/include" "-I$build/externals/zydis/zycore" "-I$dyn/externals/fmt/include" `
    "-I$dyn/externals/robin-map/include" -isystem .tools/boost_1_86_0 -c "$src/sand_x64.cpp" -o "$d/sand_x64.o"
& "$llvm/clang++.exe" @objFlags -DRD_SHORT_COMPARE -Inative/rd -c "$src/compat_cpu.cpp" -o "$d/compat_cpu.o"
$cpu=@("$d/compat_cpu.o","$d/sand_x64.o")
foreach($archive in 'src/dynarmic/libdynarmic.a','externals/mcl/src/libmcl.a','externals/fmt/libfmt.a',
                    'externals/zydis/libZydis.a','externals/zydis/zycore/libZycore.a') {
    $cpu+=(Resolve-Path "$build/$archive").Path
}
