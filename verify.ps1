#requires -Version 7.3
param(
    [Parameter(Mandatory)][ValidatePattern('^emulator-[0-9]+$')][string]$Device,
    [string]$Sdk="$PSScriptRoot/../RetroDroid/.tools/sdk",
    [string]$Inputs="$PSScriptRoot/../资源/MC1-3.4.2"
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
$adb="$Sdk/platform-tools/adb.exe"
$apk="$PSScriptRoot/out/SandLab.apk"
python "$PSScriptRoot/audit.py" $Inputs
& "$Sdk/build-tools/37.0.0/apksigner.bat" verify $apk
$entries=[IO.Compression.ZipFile]::OpenRead($apk)
try {
    $unexpected=$entries.Entries.FullName | Where-Object {
        $_ -cnotmatch '^(AndroidManifest\.xml|classes\.dex|resources\.arsc|META-INF/[^/]*|lib/|lib/arm64-v8a/|lib/arm64-v8a/libsand\.so|assets/pattern\.rgba)$'
    }
    if($unexpected){throw "Unexpected APK entries $unexpected"}
    if($entries.GetEntry('assets/pattern.rgba').Length -ne 20){throw 'Missing synthetic texture'}
} finally { $entries.Dispose() }
& $adb -s $Device shell am force-stop local.sand.lab
& $adb -s $Device install --no-incremental -r $apk
& $adb -s $Device shell am start -W -n local.sand.lab/.Probe
$deadline=[DateTime]::UtcNow.AddSeconds(15)
do {
    $processId=([string](& $adb -s $Device shell 'pidof local.sand.lab || true')).Trim()
    if ($processId) {break}
    Start-Sleep -Milliseconds 200
} while ([DateTime]::UtcNow -lt $deadline)
if($processId -notmatch '^\d+$'){throw 'No fresh process'}
$deadline=[DateTime]::UtcNow.AddSeconds(30)
do {
    $lines=& $adb -s $Device logcat -d "--pid=$processId" -s SandLab:I AndroidRuntime:E
    $result=$lines | Where-Object { $_ -match 'SandLab\s*: ARM ' } | Select-Object -Last 1
    if ($result) {
        Write-Output $result
        if ($result -notmatch 'ARM PASS \| Thumb PASS\s*$') {throw 'Probe failed'}
        return
    }
    if ($lines -match 'FATAL EXCEPTION') {throw ($lines -join [Environment]::NewLine)}
    Start-Sleep -Milliseconds 250
} while ([DateTime]::UtcNow -lt $deadline)
throw "No result for process $processId"
