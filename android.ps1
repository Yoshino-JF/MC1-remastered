# Called by build.ps1 in the disposable RetroDroid stage.
$target='aarch64-linux-android'
$abi='arm64-v8a'
if($X64) {
    $target='x86_64-linux-android'
    $abi='x86_64'
    $toolchain=$rust
    if(!$X64Sysroot) {
        $X64Sysroot="$PWD/.tools/rust-std-x86_64-linux-android"
    }
    $X64Sysroot=(Resolve-Path -LiteralPath $X64Sysroot).Path
    if(!(Test-Path "$X64Sysroot/lib/rustlib/$target/lib/libstd-*.rlib")){throw 'Missing x86_64 Android Rust std'}
    function Invoke-SandRustCompiler {
        & $toolchain --sysroot $X64Sysroot @args
        if($LASTEXITCODE){throw 'Android x86_64 compilation failed'}
    }
    $rust='Invoke-SandRustCompiler'
}
$deps=Build-InflateLibrary $target
if ($Engine) {
    $variant='engine'
    $output=if($X64){'SandEngineX64'}else{'SandEngine'}
    Add-Content "$src/storage.rs" 'pub(crate) use profile::Profile as SandProfile;'
    Set-StageText hle/compat_stdio.rs 'if data_root && changing {return Err(-30)}' 'if data_root && changing { self.plat.log(&format!("read-only asset write: {key}")); return Err(-30) }'
    Copy-Item "$project/engine/runtime.rs" "$src/engine.rs"
    Add-Content "$src/lib.rs" 'mod engine;'
    Add-Content "$src/bundle.rs" (Get-Content "$project/engine/receiver.rs" -Raw)
} else {
    $variant='tests'
    $output='SandLab'
    foreach ($mode in 'arm','thumb') {
        & "$llvm/clang.exe" --target=armv7a-linux-androideabi21 -shared -fPIC -nostdlib -fno-builtin -O1 "-m$mode" `
            '-Wl,--hash-style=sysv' '-Wl,--pack-dyn-relocs=none' '-Wl,-soname,libfixture.so' `
            "$project/tests/fixture.c" -o "$src/$mode.so"
    }
    Copy-Item "$project/bridge/probe.rs" "$src/probe_host.rs"
    Add-Content "$src/lib.rs" 'mod probe_host;'
}
$cpu=@()
$jitFlags=@()
$bridgeFlags=@('-Inative/compat/host')
if($env:RD_GLES_STATS -eq '1'){$bridgeFlags+='-DRD_GLES_STATS'}
$manifest="$project/$variant/AndroidManifest.xml"
if($Phone60) {
    $appId=if($X64){'local.sand.preview60'}else{'local.sand.phone60'}
    $label='Sandstorm'
    $version=if($Release){'android:versionCode="21" android:versionName="3.4.2-R2"'}else{'android:versionCode="19" android:versionName="3.4.2-T18"'}
    $xml=[IO.File]::ReadAllText($manifest).Replace('package="local.sand.engine"',('package="'+$appId+'" '+$version)).Replace('android:name=".Engine"','android:name="local.sand.engine.Engine"').Replace('Sand Engine Lab',$label).Replace('<application ', '<application android:icon="@mipmap/launcher" android:roundIcon="@mipmap/launcher" ').Replace('android:debuggable="true"','android:debuggable="false"')
    if(!$xml.Contains('package="'+$appId+'"') -or !$xml.Contains('android:debuggable="false"')){throw 'Invalid test manifest'}
    $manifest="$d/AndroidManifest.xml"
    [IO.File]::WriteAllText($manifest,$xml)
    Copy-Item "$project/engine/pacing.rs" $src
    Add-Content "$src/lib.rs" 'mod pacing;'
    $opts+=@('--cfg','sand_60')
} elseif($Bench) {
    $bridgeFlags+=@('-DSAND_BENCH')
    $output='SandEngineBench'
    $benchPackage=if($Jit){'local.sand.jitbench'}else{'local.sand.bench'}
    $label=if($Jit){'Sand JIT Lab'}else{'Sand Timing Lab'}
    $xml=[IO.File]::ReadAllText($manifest).Replace('package="local.sand.engine"',('package="'+$benchPackage+'"')).Replace('android:name=".Engine"','android:name="local.sand.engine.Engine"').Replace('Sand Engine Lab',$label)
    if(!$xml.Contains('package="'+$benchPackage+'"')) {throw 'Missing isolated benchmark package'}
    $manifest="$d/AndroidManifest.xml"
    [IO.File]::WriteAllText($manifest,$xml)
    $opts+=@('--cfg','sand_bench')
    Copy-Item "$project/engine/timing.rs" $src
    Add-Content "$src/lib.rs" 'mod timing;'
    Set-StageText lib.rs 'hle::dispatch(self, (pc - THUNK_BASE) / 4)' 'timing::dispatch(self, (pc - THUNK_BASE) / 4)'
}
if($Jit){ . "$project/jit-scalar.ps1" }
if($Jit -and $X64) {
    $output='SandEngineJitBench'
    $jitFlags=@('--cfg','art_jit','--cfg','rd_short_compare')
    . "$project/jit-x64.ps1"
} elseif($Jit) {
    $output='SandEngineJit'
    $jitFlags=@('--cfg','art_jit','--cfg','rd_short_compare')
    $dyn='.tools/reference/dynarmic'
    node native/compat/arm64-cache.mjs $d
    if($Phone60) {
        $file="$d/address_space.cpp"
        $cpp=[IO.File]::ReadAllText($file)
        if(!$cpp.Contains('rd_block_seen(descriptor.Value());')){throw 'Missing ARM64 cache hook'}
        [IO.File]::WriteAllText($file,$cpp.Replace('rd_block_seen(descriptor.Value());',
          'rd_block_seen(code.offset() >= bank ? code.offset() - bank : bank + code.offset());'))
    }
    $objFlags=@('--target=aarch64-linux-android29','-std=c++20','-O3','-fPIC','-fvisibility=hidden',
        "-I$dyn/src","-I$dyn/externals/mcl/include")
    & "$llvm/clang++.exe" @objFlags -DDYNARMIC_ENABLE_CPU_FEATURE_DETECTION=1 -DDYNARMIC_ENABLE_NO_EXECUTE_SUPPORT=1 `
        -DFMT_USE_USER_DEFINED_LITERALS=1 -DNDEBUG -fbracket-depth=1024 "-I$dyn/externals/oaknut/include" `
        "-I$dyn/externals/fmt/include" "-I$dyn/externals/robin-map/include" -isystem .tools/boost_1_86_0 `
        -c "$d/address_space.cpp" -o "$d/address_space.o"
    & "$llvm/clang++.exe" @objFlags -DRD_SHORT_COMPARE -DRD_ARM64_BANKS -Inative/rd `
        -c "$src/compat_cpu.cpp" -o "$d/compat_cpu.o"
    $cpu=@("$d/compat_cpu.o","$d/address_space.o")
    foreach($archive in 'src/dynarmic/libdynarmic.a','externals/mcl/src/libmcl.a','externals/fmt/libfmt.a'){
        $cpu+=(Resolve-Path "out/dynarmic-arm64/$archive").Path
    }
}
if($Phone60) {
    $output=if($X64){'MC1-X64-60-T18'}else{'MC1-ARM64-60-T18'}
    if($Release){$output=if($X64){'Sandstorm-3.4.2-R2-x64'}else{'Sandstorm-3.4.2-R2-arm64'}}
    if($env:SAND_FASTMEM_LAB -eq '1') { $output+='-FastmemLab' }
    $opts=$opts -replace '^opt-level=1$','opt-level=3'
}
& $rust @opts @jitFlags --target $target @deps --crate-name sand --crate-type staticlib "$src/lib.rs" -o "$d/core.a"
$lib=(New-Item -ItemType Directory "$d/lib/$abi").FullName
& "$llvm/clang++.exe" "--target=${target}29" -std=c++20 -shared -fPIC -O2 -Wall -Werror `
    '-Wl,-z,max-page-size=16384' '-Wl,--exclude-libs,ALL' '-Wl,--no-undefined' -static-libstdc++ -s `
    @bridgeFlags "$project/bridge/gles.cpp" "$project/$variant/egl.cpp" "$d/core.a" @cpu `
    -llog -ldl -lm -landroid -lEGL -lGLESv1_CM -o "$lib/libsand.so"
$null=New-Item -ItemType Directory "$d/classes"
$sources=@(Get-ChildItem -LiteralPath "$project/$variant" -Filter '*.java' -File | Select-Object -ExpandProperty FullName)
if($Engine){$sources+=@('DisplayLayout','FramePacer','HostState','HostFiles') | ForEach-Object {"native/compat/host/$_.java"}}
if($Engine){
    $production=if($Release){'true'}else{'false'}
    [IO.File]::WriteAllText("$d/BuildProfile.java","package local.sand.engine; final class BuildProfile { static final boolean RELEASE=$production; }")
    $sources+="$d/BuildProfile.java"
}
javac -encoding UTF-8 --release 17 -classpath $androidJar -d "$d/classes" @sources
jar --create --file "$d/classes.jar" -C "$d/classes" .
& "$buildTools/d8.bat" --min-api 29 --lib $androidJar --output $d "$d/classes.jar"
$assets=(New-Item -ItemType Directory "$d/assets").FullName
$resources=@()
if (!$Engine) {
    # Original 2x2 fixture. The guest reads this through its ordinary file API.
    [IO.File]::WriteAllBytes("$assets/pattern.rgba",[byte[]](
        82,71,66,65, 255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,255,255))
}
if($Phone60) {
    python "$project/localization/pack.py" "$Inputs/Modern-Combat-Sandstorm-HD.zip" $assets
    Copy-Item -LiteralPath "$Inputs/Modern-Combat-Sandstorm-HD.apk" -Destination "$assets/source.bin"
    Copy-Item -LiteralPath "$Inputs/Modern-Combat-Sandstorm-HD.zip" -Destination "$assets/data.bin"
    # Use the original artwork from the same input as the game.
    $icons=New-Item -ItemType Directory "$d/res/drawable-nodpi"
    $apk=[IO.Compression.ZipFile]::OpenRead("$assets/source.bin")
    try {
        $entry=$apk.GetEntry('res/drawable-hdpi/icon.png')
        if(!$entry){throw 'Missing Sandstorm launcher artwork'}
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,"$($icons.FullName)/soldier.png")
    } finally { $apk.Dispose() }
    Copy-Item -Path "$project/engine/res/*" -Destination "$d/res" -Recurse
    & "$buildTools/aapt2.exe" compile --dir "$d/res" -o "$d/icons.zip"
    $resources+= "$d/icons.zip"
}
& "$buildTools/aapt2.exe" link -0 bin -A $assets -I $androidJar --manifest $manifest -o "$d/base.apk" @resources
jar --update --file "$d/base.apk" -C $d classes.dex -C $d lib
& "$buildTools/zipalign.exe" -P 16 4 "$d/base.apk" "$d/aligned.apk"
$key="$out/lab.jks"
if(!$env:MC1_KEYSTORE_PASSWORD){throw 'Set MC1_KEYSTORE_PASSWORD for your own signing key'}
if(!(Test-Path $key)) {
    if($Release){throw 'Missing release signing key'}
    keytool -genkeypair -keystore $key -storepass:env MC1_KEYSTORE_PASSWORD -keypass:env MC1_KEYSTORE_PASSWORD -alias lab -keyalg RSA -validity 3650 -dname 'CN=Local Synthetic Test'
}
& "$buildTools/apksigner.bat" sign --ks $key --ks-pass env:MC1_KEYSTORE_PASSWORD --out "$out/$output.apk" "$d/aligned.apk"
& "$buildTools/apksigner.bat" verify "$out/$output.apk"
Write-Output "Verified $out/$output.apk"
