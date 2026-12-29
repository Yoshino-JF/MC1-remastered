#requires -Version 7.3
param(
    [Parameter(Mandatory)][ValidatePattern('^emulator-[0-9]+$')][string]$Device,
    [string]$Sdk="$PSScriptRoot/../RetroDroid/.tools/sdk",
    [switch]$Bench,
    [switch]$JitBench,
    [switch]$Phone60,
    [switch]$Preview60,
    [switch]$Live
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
$adb="$Sdk/platform-tools/adb.exe"
$layers=& $adb -s $Device shell dumpsys SurfaceFlinger --list
if(@($Bench,$JitBench,$Phone60,$Preview60 | Where-Object {$_}).Count -gt 1){throw 'Select one test package'}
$package=if($Phone60){'local.sand.phone60'}elseif($Preview60){'local.sand.preview60'}elseif($JitBench){'local.sand.jitbench'}elseif($Bench){'local.sand.bench'}else{'local.sand.engine'}
$prefix=[regex]::Escape("SurfaceView[$package/local.sand.engine.Engine]")
$layer=$layers | Where-Object {$_ -match "$prefix.*BLAST"} | Select-Object -First 1
if(!$layer -or $layer -notmatch "RequestedLayerState\{([a-zA-Z0-9]+ $prefix\(BLAST\)#\d+) ") {
    throw 'No active Sand Engine SurfaceView on this emulator'
}
$surface=$Matches[1]
function Get-SandPresentationTimes {
    $samples=& $adb -s $Device shell "dumpsys SurfaceFlinger --latency '$surface'"
    $samples | ForEach-Object {
        if($_ -match '^\d+\s+(\d+)\s+\d+') {
            $time=[long]$Matches[1]
            if($time -gt 0 -and $time -lt [long]::MaxValue){$time}
        }
    } | Sort-Object -Unique
}
$times=@(Get-SandPresentationTimes)
if($times.Count -lt 2){throw 'Insufficient frame history'}
if($Live) {
    # SurfaceFlinger may retain only ~64 frames. Merge overlapping windows
    # from the same layer and reject gaps instead of undercounting fast scenes.
    $times=@($times[-1])
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while($times[-1]-$times[0] -lt 10000000000) {
        if($timer.Elapsed.TotalSeconds -gt 18){throw 'Surface presentation stalled'}
        Start-Sleep -Milliseconds 600
        $next=@(Get-SandPresentationTimes)
        $last=$times[-1]
        if($next -notcontains $last){throw 'Surface changed or presentation history lost'}
        $times+=@($next | Where-Object {$_ -gt $last})
    }
}
$recent=@($times | Where-Object {$_ -gt $times[-1]-10000000000})
if($recent.Count -lt 2){throw 'Fewer than two presentations in the sample'}
$seconds=($recent[-1]-$recent[0])/1e9
$intervals=@(for($i=1;$i -lt $recent.Count;$i++){
    ($recent[$i]-$recent[$i-1])/1e6
})
[Array]::Sort($intervals)
[PSCustomObject]@{
    Frames=$recent.Count
    Seconds=[Math]::Round($seconds,3)
    FPS=[Math]::Round(($recent.Count-1)/$seconds,2)
    P95ms=[Math]::Round($intervals[[Math]::Ceiling(.95*$intervals.Count)-1],2)
    P99ms=[Math]::Round($intervals[[Math]::Ceiling(.99*$intervals.Count)-1],2)
}
