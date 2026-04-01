
import os
import numpy as np
from scipy.io import wavfile

files = [
    "1kHzReference", "WhiteNoise", "LowFreqSweep",
    "StereoImaging", "MultiToneClose", "BeeMoved48k"
]

print("Trimming v2 files (float32)...")
for f in files:
    inf = f"build/Release/test_output/{f}_hsv_v2.wav"
    outf = f"build/Release/test_output/{f}_hsv_v1.wav"  # using v1 suffix as requested
    outf_t = f"build/Release/test_output/{f}_hsv_v1_trimmed.wav"
    
    if os.path.exists(inf):
        sr, d = wavfile.read(inf)
        if len(d) > 12288:
            wavfile.write(outf_t, sr, d[12288:])
            print(f"Trimmed {f} length: {len(d[12288:])} samples")
            # also save a copy to untrimmed v1 just in case user wants those
            wavfile.write(outf, sr, d)
        else:
            print(f"File too short: {f}")
    else:
        print(f"Skipped {f} (missing)")

