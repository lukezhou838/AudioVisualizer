$exe = ".\build\Release\AVA 10.3.exe"
$outDir = "test_output"

$tests = @(
    "1kHzReference",
    "WhiteNoise",
    "LowFreqSweep",
    "StereoImaging",
    "MultiToneClose",
    "BeeMoved48k"
)

foreach ($f in $tests) {
    if ($f -in @("1kHzReference")) { continue } # skip if already done
    $original = "${outDir}\${f}_original.wav"
    $out = "${outDir}\${f}_hsv_v4.wav"
    
    Write-Host "Running codec-test on $f..."
    # Launch AVA
    $p = Start-Process -FilePath $exe -ArgumentList "--codec-test --audio-file ""$original"" --record ""$out""" -PassThru
    
    # Wait for completion token or timeout
    $timeout = 90
    $waited = 0
    while (-not $p.HasExited -and $waited -lt $timeout) {
        Start-Sleep -Seconds 1
        $waited++
    }
    
    if (-not $p.HasExited) {
        Write-Host "Process timed out. Killing it."
        $p | Stop-Process -Force
    }
    
    Start-Sleep -Seconds 1
}
