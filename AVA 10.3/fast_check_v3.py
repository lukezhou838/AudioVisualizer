import scipy.io.wavfile as wavfile
import numpy as np

def fast_snr(ref_file, cmp_file):
    sr, ref = wavfile.read(ref_file)
    _, cmp = wavfile.read(cmp_file)
    
    # ensure float32
    if ref.dtype == np.int32:
        ref = ref.astype(np.float32) / 2147483648.0
    else:
        ref = ref.astype(np.float32)
        
    if cmp.dtype == np.int32:
        cmp = cmp.astype(np.float32) / 2147483648.0
    else:
        cmp = cmp.astype(np.float32)
        
    length = min(len(ref), len(cmp))
    if length == 0: return -999.0
    
    ref = ref[:length]
    cmp = cmp[:length]
    
    diff = ref - cmp
    noise_power = np.mean(diff**2)
    sig_power = np.mean(ref**2)
    
    if noise_power < 1e-25: return 200.0
    
    snr = 10 * np.log10(sig_power / noise_power)
    return snr

files = ["1kHzReference", "WhiteNoise", "LowFreqSweep", "StereoImaging", "MultiToneClose", "BeeMoved48k"]
for f in files:
    snr = fast_snr(f"build/Release/test_output/{f}_original.wav", f"build/Release/test_output/{f}_hsv_v3_trimmed.wav")
    print(f"SNR for {f}: {snr:.2f} dB")
