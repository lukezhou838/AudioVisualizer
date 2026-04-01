import os
import wave
import struct
import math
import io

def calculate_null(orig_path, test_path, trim_samples):
    try:
        with wave.open(orig_path, "rb") as w1, wave.open(test_path, "rb") as w2:
            n = min(w1.getnframes(), w2.getnframes() - trim_samples)
            if n <= 0: return None
            
            w2.readframes(trim_samples)
            
            d1 = w1.readframes(n)
            d2 = w2.readframes(n)
            
            s1 = struct.unpack(f"{n*2}f", d1)
            s2 = struct.unpack(f"{n*2}f", d2)
            
            sq_diff = 0.0
            for i in range(len(s1)):
                diff = s1[i] - s2[i]
                sq_diff += diff * diff
                
            rms_diff = math.sqrt(sq_diff / len(s1))
            if rms_diff == 0: return 999.0
            null_db = -20 * math.log10(rms_diff)
            return null_db
    except Exception as e:
        return str(e)

files = [
    "1kHzReference", "WhiteNoise", "LowFreqSweep", 
    "StereoImaging", "MultiToneClose", "BeeMoved48k"
]

with open("v8_results.txt", "w") as out:
    for f in files:
        orig = f"build/Release/test_output/{f}_original.wav"
        v8 = f"build/Release/test_output/{f}_fftifft_v8.wav"
        if os.path.exists(v8):
            null = calculate_null(orig, v8, 12288)
            out.write(f"{f}: {null} dB\n")
        else:
            out.write(f"{f}: missing\n")
print("Done checking.")
