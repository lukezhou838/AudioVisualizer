import os
import math
import numpy as np
from scipy.io import wavfile

def analyze_v4(orig_path, test_path):
    try:
        sr1, d1 = wavfile.read(orig_path)
        sr2, d2 = wavfile.read(test_path)

        n = min(len(d1), len(d2))

        # trim edges to avoid startup/tail transients, use middle 50%
        start = n // 4
        end = n * 3 // 4

        y1 = d1[start:end].astype(np.float64)
        y2 = d2[start:end].astype(np.float64)

        if len(y1.shape) > 1:
            y1 = y1[:, 0]  # Just use left channel for gain calc
            y2 = y2[:, 0]

        # Gain diff (RMS)
        rms_ref = np.sqrt(np.mean(y1**2))
        rms_test = np.sqrt(np.mean(y2**2))
        
        gain_db = 20 * math.log10(rms_test / rms_ref) if rms_ref > 0 else 0

        # Calculate null with this gain offset directly applied
        k = np.sum(y1 * y2) / np.sum(y2 * y2)
        y2_adjusted = y2 * k
        diff = y1 - y2_adjusted
        rms_diff = np.sqrt(np.mean(diff**2))

        null_db = 20 * math.log10(rms_ref / rms_diff) if rms_diff > 0 else 999
        null_db_uncorrelated = 20 * math.log10(rms_ref / np.sqrt(np.mean((y1 - y2)**2))) if np.mean((y1-y2)**2) > 0 else 999
        
        return round(null_db, 2), round(gain_db, 4), round(null_db_uncorrelated, 2)

    except Exception as e:
        return str(e), 0, 0

files = ["1kHzReference", "WhiteNoise", "LowFreqSweep", "StereoImaging", "MultiToneClose", "BeeMoved48k"]

print("--- V4 Amplitude Gain Analysis ---")
for f in files:
    orig = f"build/Release/test_output/{f}_original.wav"
    v4 = f"build/Release/test_output/{f}_hsv_v4_trimmed.wav"
    null_corr, gain, null_uncorr = analyze_v4(orig, v4)
    print(f"{f}: Gain Error = {gain: .2f} dB | Correlated Null = {null_corr} dB (Raw Null = {null_uncorr} dB)")
