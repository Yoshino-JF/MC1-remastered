#requires -Version 7.3
# Start on a stationary scene in the isolated x86_64 JIT lab, before F9.
# The only input sent is one F9. Leave the process running after the comparison.
param(
    [Parameter(Mandatory)][ValidatePattern('^emulator-[0-9]+$')][string]$Device,
    [string]$Sdk="$PSScriptRoot/../../RetroDroid/.tools/sdk"
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
function Invoke-JitAdb { & "$Sdk/platform-tools/adb.exe" -s $Device @args }
$app='local.sand.jitbench'
$processId=([string](Invoke-JitAdb shell pidof $app)).Trim()
if($processId -notmatch '^\d+$'){throw 'Start the interactive JIT lab first'}
function Assert-JitLab {
    $focus=Invoke-JitAdb shell dumpsys window | Select-String 'mCurrentFocus='
    if("$focus" -notlike "* $app/*" -or (Invoke-JitAdb shell pidof $app) -ne $processId){
        throw 'JIT lab process or focus changed'
    }
}
function Get-JitWindows {
    $rows=Invoke-JitAdb logcat -d "--pid=$processId" -s SandEngine:I
    $failure=$rows | Select-String 'RESULT |FAIL |render failed|EGL rebind failed|audio callback failed'
    if($failure){throw $failure[0].Line}
    foreach($line in $rows) {
        if($line -notmatch 'timing end=(\d+) n=48 '){continue}
        $row=@{frame=[long]$Matches[1]}
        foreach($key in 'guest_est','gl_est','hle_est','swap','wait','glcalls','jit_cache','jit_used','jit_blocks','jit_flushes','jit_last_entries','mode'){
            if($line -notmatch " $key=([\d.]+) "){throw "Missing $key in timing report"}
            $row[$key]=[double]$Matches[1]
        }
        $row.adaptive=$line -match 'adaptive=true'
        [PSCustomObject]$row
    }
}
function Measure-JitScene([string]$backend,[long]$capacity) {
    Assert-JitLab
    $start=Get-JitWindows | Select-Object -Last 1
    if(!$start -or $start.jit_cache -ne $capacity){throw "Expected $backend before sampling"}
    $fps=& "$PSScriptRoot/../measure.ps1" -Device $Device -Sdk $Sdk -JitBench -Live
    Assert-JitLab
    # Exclude the first (potentially partial) window after the starting frame.
    $windows=@(Get-JitWindows | Where-Object {$_.frame -gt $start.frame+48})
    if($windows.Count -lt 2){throw 'Not enough complete timing windows'}
    foreach($w in $windows){
        if($w.jit_cache -ne $capacity -or $w.mode -ne 2 -or !$w.adaptive){throw 'Execution or pacing changed'}
        if($capacity -and ($w.jit_used -le 0 -or $w.jit_blocks -le 0 -or $w.jit_last_entries -le 0)){
            throw 'No evidence of active translation'
        }
    }
    $last=$windows[-1]
    $result=[ordered]@{backend=$backend;pid=$processId;fps=$fps.FPS;frames=$fps.Frames;seconds=$fps.Seconds;
        windows=$windows.Count;cache_bytes=$last.jit_cache;used_bytes=$last.jit_used;
        blocks=$last.jit_blocks;flushes=$last.jit_flushes}
    foreach($key in 'guest_est','gl_est','hle_est','swap','wait','glcalls','jit_last_entries'){
        $result[$key]=[Math]::Round(($windows | Measure-Object -Property $key -Average).Average,3)
    }
    [PSCustomObject]$result
}
Measure-JitScene 'interpreter' 0
Assert-JitLab
Invoke-JitAdb shell input keyevent KEYCODE_F9
$deadline=[DateTime]::UtcNow.AddSeconds(25)
do {
    Start-Sleep -Milliseconds 500
    Assert-JitLab
    $warm=@(Get-JitWindows | Where-Object {$_.jit_cache -eq 192MB})
    if($warm.Count -ge 2){break}
} while([DateTime]::UtcNow -lt $deadline)
if($warm.Count -lt 2){throw 'No two 192 MiB JIT timing windows after F9'}
Measure-JitScene 'Dynarmic' 192MB
