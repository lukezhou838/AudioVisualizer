$files = @("1kHzReference", "WhiteNoise", "LowFreqSweep", "StereoImaging", "MultiToneClose", "BeeMoved48k")
foreach ($f in $files) {
    Write-Host "Running codec-test on $f"
    & ".\build\Release\AVA 10.3.exe" --codec-test --audio-file "build\Release\test_output\${f}_original.wav" --record "build\Release\test_output\${f}_hsv_v3.wav" --duration 65
}
