#!/usr/bin/env pwsh
$ErrorActionPreference = "Stop"

$exe = ".\AVA 10.3.exe"
$outDir = "test_output"

$tests = @(
    "1kHzReference",
    "WhiteNoise",
    "LowFreqSweep",
    "StereoImaging",
    "MultiToneClose",
    "BeeMoved48k"
)

Set-Location "build\Release"

foreach ($f in $tests) {
    $original = "${outDir}\${f}_original.wav"
    $out = "${outDir}\${f}_hsv_v4.wav"
    
    if (Test-Path $out) { Remove-Item $out -Force }

    Write-Host "Running codec-test on $f..."
    $p = Start-Process -FilePath $exe -ArgumentList "--codec-test", "--audio-file", "$original", "--record", "$out", "-v" -PassThru
    
    try {
        Wait-Process -Id $p.Id -Timeout 120
    } catch {
        Write-Warning "Process timed out. Forcing stop."
        Stop-Process -Id $p.Id -Force
    }

    if (Test-Path $out) {
        $size = (Get-Item $out).Length
        Write-Host "Success: Generated $out ($size bytes)" -ForegroundColor Green
    } else {
        Write-Host "Failed to generate $out" -ForegroundColor Red
    }
}
Set-Location "..\.." 

