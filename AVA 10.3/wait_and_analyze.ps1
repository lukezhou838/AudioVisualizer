while ($true) {
    if (Test-Path "build\Release\test_output\BeeMoved48k_hsv_v5.wav") {
        $sz = (Get-Item "build\Release\test_output\BeeMoved48k_hsv_v5.wav").Length
        if ($sz -gt 15200000) {
            Write-Host "BeeMoved48k is done ($sz bytes)!"
            break
        }
    }
    Write-Host "Waiting..."
    Start-Sleep -Seconds 10
}
python trim_all_v5.py
python run_v5_core_dsp.py
