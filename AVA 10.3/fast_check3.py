import os
import math
import numpy as np
from scipy.io import wavfile

def calculate_null(orig_path, test_path, trim_samples):
    try:
        sr1, d1 = wavfile.read(orig_path)
        sr2, d2 = wavfile.read(test_path)
        
        d2 = d2[trim_samples:]
        n = min(len(d1), len(d2))
        
        # trim edges to avoid startup/tail transients, just middle 50%
        start = n // 4
        end = n * 3 // 4
        
        y1 = d1[start:end].astype(np.float64)
        y2 = d2[start:end].astype(np.float64)
        
        k = np.sum(y1 * y2) / np.sum(y2 * y2)
        
        y2_adjusted = y2 * k
        diff = y1 - y2_adjusted
        rms = np.sqrt(np.mean(diff**2))
        
        rms_ref = np.sqrt(np.mean(y1**2))
        null_db = 20 * math.log10(rms_ref / rms)
        
        return round(null_db, 2), round(k, 5)
        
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
    res = calculate_null(orig, v8, 12288)
    print(f"{f}: Null Depth = {res[0]} dB, Gain = {res[1]}")
