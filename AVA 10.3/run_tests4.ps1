$exe = ".\build\Release\AVA 10.3.exe"
$outDir = "test_output"

$tests = @(
    @{ file="1kHzReference"; dur=61 },
    @{ file="WhiteNoise"; dur=3 },
    @{ file="LowFreqSweep"; dur=12 },
    @{ file="StereoImaging"; dur=3 },
    @{ file="MultiToneClose"; dur=3 },
    @{ file="BeeMoved48k"; dur=40 }
)

foreach ($t in $tests) {
    $f = $t.file
    $original = "${outDir}\${f}_original.wav"
    $out = "${outDir}\${f}_hsv_v4.wav"
    
    Write-Host "Running codec-test on $f..."
    # Launch AVA, let it run then kill it
    Start-Process -FilePath $exe -ArgumentList "--codec-test --audio-file ""$original"" --record ""$out""" -PassThru | Wait-Process -Timeout $t.dur
}
