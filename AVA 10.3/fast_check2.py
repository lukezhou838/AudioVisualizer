import os
import math
import numpy as np
from scipy.io import wavfile

def calculate_null(orig_path, test_path, trim_samples):
    try:
        sr1, d1 = wavfile.read(orig_path)
        sr2, d2 = wavfile.read(test_path)
        
        if len(d2) <= trim_samples:
            return None
            
        d2 = d2[trim_samples:]
        n = min(len(d1), len(d2))
        if n == 0: return None
        
        d1 = d1[:n]
        d2 = d2[:n]
        
        # apply COLA factor correction?
        # Let's just calculate raw RMS diff
        diff = d1 - d2
        rms = np.sqrt(np.mean(diff**2))
        
        if rms == 0: return 999.0
        null_db = -20 * math.log10(rms)
        return round(null_db, 2)
        
    except Exception as e:
        return str(e)

files = [
    "1kHzReference", "WhiteNoise", "LowFreqSweep", 
    "StereoImaging"
]

print("--- Fast Null Depth Check (Bypass Mode v8) ---")
for f in files:
    orig = f"build/Release/test_output/{f}_original.wav"
    v8 = f"build/Release/test_output/{f}_fftifft_v8.wav"
    if os.path.exists(v8):
        null = calculate_null(orig, v8, 12288)
        print(f"{f}: Null Depth = {null} dB")
    else:
        print(f"{f}: FILE MISSING")
