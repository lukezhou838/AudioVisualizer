import os
import numpy as np
from scipy.io import wavfile

files = [
    "1kHzReference", "WhiteNoise", "LowFreqSweep", 
    "StereoImaging", "MultiToneClose", "BeeMoved48k"
]

print("Trimming v5 files (float32)...")
for f in files:
    inf = f"build/Release/test_output/{f}_hsv_v5.wav"
    outf = f"build/Release/test_output/{f}_hsv_v5_trimmed.wav"
    # also trim the original for deltawave logic if not already done
    orig = f"build/Release/test_output/{f}_original.wav"
    orig_trim = f"build/Release/test_output/{f}_original_trimmed.wav"

    if os.path.exists(orig) and not os.path.exists(orig_trim):
        sr, d = wavfile.read(orig)
        wavfile.write(orig_trim, sr, d) # DeltaWave needs equal lengths ideally or just raw original

    if os.path.exists(inf):
        sr, d = wavfile.read(inf)
        if len(d) > 12288:
            wavfile.write(outf, sr, d[12288:])
            print(f"Trimmed {f}")
        else:
            print(f"File too short: {f}")
    else:
        print(f"Missing {inf}")
