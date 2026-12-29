#requires -Version 7.3
# Exercise a live benchmark at the current scene, without installing or resetting it.
param(
    [Parameter(Mandatory)][ValidatePattern('^emulator-[0-9]+$')][string]$Device,
    [string]$Sdk="$PSScriptRoot/../../RetroDroid/.tools/sdk",
    [ValidateRange(950,30000)][int]$BackgroundMs=950,
    [switch]$CheckMusic,
    [switch]$JitBench
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
function Invoke-ResumeAdb { & "$Sdk/platform-tools/adb.exe" -s $Device @args }
function Assert-ResumeFocus([string]$package) {
    $focus=Invoke-ResumeAdb shell dumpsys window | Select-String 'mCurrentFocus='
    if("$focus" -notlike "* $package/*") {
        throw "Expected $package in foreground, found $focus"
    }
}
$bench=if($JitBench){'local.sand.jitbench'}else{'local.sand.bench'}
Assert-ResumeFocus $bench
$processId=([string](Invoke-ResumeAdb shell pidof $bench)).Trim()
if($processId -notmatch '^\d+$') {throw 'No unique benchmark process'}
function Get-ResumeLog {
    Invoke-ResumeAdb logcat -d -v epoch "--pid=$processId" -s SandEngine:I AndroidRuntime:E
}
$framePattern='^\s*[\d.]+\s+\d+\s+(\d+)\s+I SandEngine:\s+timing end=(\d+) '
$prior=Get-ResumeLog | Select-String $framePattern | Select-Object -Last 1
if(!$prior) {throw 'Wait for at least one benchmark timing window before testing'}
$threadId=$prior.Matches[0].Groups[1].Value
$before=[long]$prior.Matches[0].Groups[2].Value
if($CheckMusic) {
    $music=Get-ResumeLog | Select-String 'music (progress|paused|started|stopped|request|missing|decode failed|load failed|state failed) ' | Select-Object -Last 1
    if(!$music -or $music.Line -notmatch 'music progress id=(\d+) pos=\d+ active=true') {
        throw 'Wait for active benchmark music on the title screen, main menu or briefing'
    }
    $track=$Matches[1]
}
$start=([string](Invoke-ResumeAdb shell date '+%s.%3N')).Trim()
if($start -notmatch '^\d+\.\d+$') {throw 'Missing emulator time'}
Assert-ResumeFocus $bench
Invoke-ResumeAdb shell am start -W -n local.sand.lab/.Probe | Out-Null
Start-Sleep -Milliseconds $BackgroundMs
Assert-ResumeFocus 'local.sand.lab'
Invoke-ResumeAdb shell am start -W -n "$bench/local.sand.engine.Engine" | Out-Null
Assert-ResumeFocus $bench
# A 48-frame reporting window can span the entire mission load.
$deadline=[DateTime]::UtcNow.AddSeconds(45)
do {
    if((Invoke-ResumeAdb shell pidof $bench) -ne $processId) {throw 'Benchmark process changed'}
    $lines=@(Get-ResumeLog | Where-Object {$_ -match '^\s*([\d.]+) ' -and [double]$Matches[1] -ge [double]$start})
    $problem=$lines | Select-String 'nativeDestroy|RESULT |FAIL |FATAL EXCEPTION|save profile=|surface stopped|swap failed|EGL rebind failed|audio callback failed|music (missing|decode failed|load failed|state failed)'
    if($problem) {throw "Unexpected renderer teardown or error: $($problem[0].Line)"}
    $events=@($lines | Select-String "\s$threadId\s+I SandEngine:\s+returned native(Pause|Resume) ")
    $latest=$lines | Select-String $framePattern | Select-Object -Last 1
    if($events.Count -eq 2 -and $events[0].Line -match 'nativePause' -and $events[1].Line -match 'nativeResume' -and
        $latest -and $latest.LineNumber -gt $events[1].LineNumber -and $latest.Matches[0].Groups[1].Value -eq $threadId) {
        $after=[long]$latest.Matches[0].Groups[2].Value
        if($after -gt $before) {
            if($CheckMusic) {
                $audio=@($lines | Select-String 'music (paused|started|progress|request|stopped) ')
                if($audio.Count -lt 3) {Start-Sleep -Milliseconds 350;continue}
                if($audio.Count -ne 3 -or $audio[0].Line -notmatch "music paused id=$track pos=(\d+)") {
                    throw "Expected one pause, resume and progress for track $track"
                }
                $paused=[long]$Matches[1]
                if($audio[1].Line -notmatch "music started id=$track pos=(\d+) duration=(\d+) loop=(true|false)") {
                    throw "Track $track did not resume"
                }
                $resumed=[long]$Matches[1]
                $duration=[long]$Matches[2]
                $loops=$Matches[3] -eq 'true'
                if($duration -le 0 -or $audio[2].Line -notmatch "music progress id=$track pos=(\d+) active=true") {
                    throw "No active playback for track $track"
                }
                $position=[long]$Matches[1]
                # Account for a loop boundary and a short audio buffer at pause.
                $drift=[Math]::Abs($resumed-$paused)
                $advance=$position-$resumed
                if($loops) {
                    $drift=[Math]::Min($drift,$duration-$drift)
                    $advance=($advance+$duration)%$duration
                }
                if($drift -gt 450 -or $advance -lt 400 -or $advance -gt 3000) {
                    throw "Unexpected playback positions $paused -> $resumed -> $position"
                }
                Write-Output "PASS music id=$track paused_ms=$paused resumed_ms=$resumed progress_ms=$position"
            }
            Assert-ResumeFocus $bench
            Write-Output "PASS pid=$processId tid=$threadId pause/resume frames=$before->$after background_ms=$BackgroundMs"
            return
        }
    }
    Start-Sleep -Milliseconds 350
} while([DateTime]::UtcNow -lt $deadline)
throw "No matching pause, resume and new timing window on renderer $threadId"
