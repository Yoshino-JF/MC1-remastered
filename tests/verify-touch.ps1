#requires -Version 7.3
param([Parameter(Mandatory)][ValidatePattern('^emulator-[0-9]+$')][string]$Device,
      [switch]$Scene,[string]$RetroDroid="$PSScriptRoot/../../RetroDroid")
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
$project=(Resolve-Path "$PSScriptRoot/..").Path
$rd=(Resolve-Path -LiteralPath $RetroDroid).Path
$adb="$rd/.tools/sdk/platform-tools/adb.exe"
$d=(New-Item -ItemType Directory "$project/out/touch-$([guid]::NewGuid().ToString('N'))").FullName
Push-Location $rd
try {
    . ./env.ps1
    javac --release 17 -classpath $androidJar -d $d "$project/tests/touch/TouchProbe.java"
    & "$buildTools/d8.bat" --min-api 29 --lib $androidJar --output $d "$d/local/sand/touchtest/TouchProbe.class"
    & "$buildTools/aapt2.exe" link -I $androidJar --manifest "$project/tests/touch/AndroidManifest.xml" -o "$d/test.apk"
    jar --update --file "$d/test.apk" -C $d classes.dex
    & "$buildTools/apksigner.bat" sign --ks "$project/out/lab.jks" --ks-pass env:MC1_KEYSTORE_PASSWORD "$d/test.apk"
    & $adb -s $Device install -r --no-incremental "$d/test.apk"
    $result=& $adb -s $Device shell am instrument -w local.sand.touchtest/.TouchProbe
    $result
    if($result -notcontains 'INSTRUMENTATION_RESULT: touch=PASS'){throw 'Android touch test failed'}
    if($Scene) {& $adb -s $Device shell am instrument -e mode scene local.sand.touchtest/.TouchProbe}
} finally {Pop-Location}
