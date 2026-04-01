import os
import math
import numpy as np
from scipy.io import wavfile
from scipy.signal import correlate

def calculate_null_auto(orig_path, test_path):
    try:
        sr1, d1 = wavfile.read(orig_path)
        sr2, d2 = wavfile.read(test_path)
        
        # use channel 0 for correlation
        y1 = d1[:sr1*2, 0]
        y2 = d2[:sr1*2+24000, 0]
        
        corr = correlate(y2, y1, mode="valid")
        lag = np.argmax(np.abs(corr))
        
        d2 = d2[lag:]
        n = min(len(d1), len(d2))
        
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
        
        return round(null_db, 2), round(k, 5), lag
        
    except Exception as e:
        return str(e)

files = [
    "1kHzReference", "WhiteNoise", "LowFreqSweep", 
    "StereoImaging"
]

print("--- Fast Null Depth (Auto-Align) v8 ---")
for f in files:
    orig = f"build/Release/test_output/{f}_original.wav"
    v8 = f"build/Release/test_output/{f}_fftifft_v8.wav"
    res = calculate_null_auto(orig, v8)
    print(f"{f}: Null Depth = {res[0]} dB, Gain = {res[1]}, Lag = {res[2]} frames")
