import glob
import os
import scipy.io.wavfile as wavfile
import numpy as np

os.chdir("build/Release/test_output")

files = glob.glob("*_hsv_v4.wav")
trim_samples = 12288

for f in files:
    sr, data = wavfile.read(f)
    print(f"Read {f}: {len(data)} samples")
    
    if len(data) > trim_samples:
        trimmed = data[trim_samples:]
        out_name = f.replace("_hsv_v4.wav", "_hsv_v4_trimmed.wav")
        wavfile.write(out_name, sr, trimmed)
        print(f"  -> Wrote {out_name}: {len(trimmed)} samples")
    else:
        print(f"  -> File too short to trim!")
