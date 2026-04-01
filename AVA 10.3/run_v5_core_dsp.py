import sys
import os

# Add core_dsp to path
sys.path.append(r"C:\Users\HAL\Documents\Projects\- tools\- audio analyser\- Deltawave ripoff - audio file comparer and analyser")

import core_dsp

files = [
    "1kHzReference", "WhiteNoise", "LowFreqSweep", 
    "StereoImaging", "MultiToneClose", "BeeMoved48k"
]

print("=== V5 core_dsp.py Analysis ===")

for f in files:
    ref = f"build/Release/test_output/{f}_original_trimmed.wav"
    cmp = f"build/Release/test_output/{f}_hsv_v5_trimmed.wav"
    
    if os.path.exists(ref) and os.path.exists(cmp):
        print(f"\n--- {f} ---")
        try:
            results = core_dsp.analyze_audio(ref, cmp)
            for k, v in results.items():
                print(f"  {k}: {v}")
        except Exception as e:
            print(f"  Error analyzing {f}: {e}")
    else:
        print(f"\n--- {f} (Missing files!) ---")
