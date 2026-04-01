import scipy.io.wavfile as wavfile
import numpy as np

def fast_corr(ref_file, cmp_file):
    sr, ref = wavfile.read(ref_file)
    _, cmp = wavfile.read(cmp_file)
    
    if ref.dtype == np.int32: ref = ref.astype(np.float32) / 2147483648.0
    else: ref = ref.astype(np.float32)
    if cmp.dtype == np.int32: cmp = cmp.astype(np.float32) / 2147483648.0
    else: cmp = cmp.astype(np.float32)
        
    if len(ref.shape) > 1: ref = ref[:,0]
    if len(cmp.shape) > 1: cmp = cmp[:,0]
    
    start_search = 12000
    end_search = 13000
    
    best_lag = 0
    best_corr = -1
    
    # Check a chunk
    chunk_size = 48000
    ref_chunk = ref[48000:48000+chunk_size]
    
    for lag in range(start_search, end_search):
        cmp_chunk = cmp[48000+lag:48000+lag+chunk_size]
        if len(cmp_chunk) < chunk_size: break
        
        corr = np.corrcoef(ref_chunk, cmp_chunk)[0,1]
        if corr > best_corr:
            best_corr = corr
            best_lag = lag
            
    print(f"{ref_file}: best lag {best_lag}, corr {best_corr:.4f}")

fast_corr("build/Release/test_output/WhiteNoise_original.wav", "build/Release/test_output/WhiteNoise_hsv_v3.wav")
fast_corr("build/Release/test_output/1kHzReference_original.wav", "build/Release/test_output/1kHzReference_hsv_v3.wav")
