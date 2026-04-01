import os
import numpy as np
from scipy.io import wavfile

files = [
    "1kHzReference", "WhiteNoise", "LowFreqSweep", 
    "StereoImaging", "MultiToneClose", "BeeMoved48k"
]

print("Trimming v8 files (float32)...")
for f in files:
    inf = f"build/Release/test_output/{f}_fftifft_v8.wav"
    outf = f"build/Release/test_output/{f}_fftifft_v8_trimmed.wav"
    if os.path.exists(inf):
        sr, d = wavfile.read(inf)
        if len(d) > 12288:
            wavfile.write(outf, sr, d[12288:])
            print(f"Trimmed {f}")
        else:
            print(f"File too short: {f}")
    else:
        print(f"Skipped {f} (missing)")
