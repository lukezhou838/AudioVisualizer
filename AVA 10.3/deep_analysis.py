"""Deep analysis of source vs result WAV to understand dynamic character change."""
import numpy as np
import soundfile as sf
import sys

SRC = r"C:\Users\HAL\Documents\Projects\- tools\- audio analyser\AVA 10.3\build\Release\test_output\001_A_source_17746498694123570.wav"
RES = r"C:\Users\HAL\Documents\Projects\- tools\- audio analyser\AVA 10.3\build\Release\test_output\001_B_result_17746498694123570.wav"

def analyze(path, label):
    data, sr = sf.read(path, dtype='float32')
    if data.ndim == 2:
        mono = data.mean(axis=1)
        ch = data.shape[1]
    else:
        mono = data
        ch = 1
    
    print(f"\n{'='*70}")
    print(f"  {label}")
    print(f"  {path}")
    print(f"{'='*70}")
    print(f"  Sample rate: {sr} Hz")
    print(f"  Channels: {ch}")
    print(f"  Duration: {len(mono)/sr:.3f}s ({len(mono)} samples)")
    print(f"  Peak: {np.max(np.abs(mono)):.6f}")
    print(f"  RMS: {np.sqrt(np.mean(mono**2)):.6f}")
    
    # FFT of entire file to find dominant frequency
    N = len(mono)
    fft = np.fft.rfft(mono)
    mag = np.abs(fft)
    freqs = np.fft.rfftfreq(N, 1.0/sr)
    
    # Top 10 peaks
    top_idx = np.argsort(mag)[-10:][::-1]
    print(f"\n  Top 10 frequency components (full-file FFT):")
    for j, idx in enumerate(top_idx):
        print(f"    {j+1}. {freqs[idx]:10.2f} Hz  mag={mag[idx]:12.2f}  ({20*np.log10(mag[idx]/N+1e-30):+.1f} dB)")
    
    # Time-varying analysis: split into 1-second chunks
    chunk_dur = 1.0  # seconds
    chunk_samples = int(chunk_dur * sr)
    n_chunks = len(mono) // chunk_samples
    
    print(f"\n  Time-varying spectral analysis ({n_chunks} x {chunk_dur}s chunks):")
    print(f"  {'Time':>8s}  {'Peak Freq':>10s}  {'Peak Mag':>10s}  {'RMS':>10s}  {'Spectral Centroid':>18s}  {'Top3 Freqs':>30s}")
    
    centroids = []
    peak_freqs = []
    rms_vals = []
    
    for i in range(n_chunks):
        chunk = mono[i*chunk_samples:(i+1)*chunk_samples]
        cfft = np.fft.rfft(chunk)
        cmag = np.abs(cfft)
        cfreqs = np.fft.rfftfreq(chunk_samples, 1.0/sr)
        
        # Peak frequency
        peak_idx = np.argmax(cmag[1:]) + 1  # skip DC
        peak_freq = cfreqs[peak_idx]
        peak_mag = cmag[peak_idx]
        
        # RMS
        chunk_rms = np.sqrt(np.mean(chunk**2))
        
        # Spectral centroid
        total_energy = np.sum(cmag[1:]**2)
        if total_energy > 0:
            centroid = np.sum(cfreqs[1:] * cmag[1:]**2) / total_energy
        else:
            centroid = 0
        
        # Top 3 frequencies
        top3 = np.argsort(cmag[1:])[-3:][::-1] + 1
        top3_str = ", ".join(f"{cfreqs[t]:.0f}Hz" for t in top3)
        
        centroids.append(centroid)
        peak_freqs.append(peak_freq)
        rms_vals.append(chunk_rms)
        
        print(f"  {i*chunk_dur:7.1f}s  {peak_freq:10.2f}  {peak_mag:10.2f}  {chunk_rms:10.6f}  {centroid:18.2f}  {top3_str:>30s}")
    
    # Stability metrics
    print(f"\n  Stability metrics:")
    print(f"    Peak freq: mean={np.mean(peak_freqs):.2f} Hz, std={np.std(peak_freqs):.4f} Hz")
    print(f"    Centroid:  mean={np.mean(centroids):.2f} Hz, std={np.std(centroids):.2f} Hz")
    print(f"    RMS:       mean={np.mean(rms_vals):.6f}, std={np.std(rms_vals):.6f}")
    
    # Short-time FFT analysis (finer: 50ms windows)
    print(f"\n  Fine-grained STFT (50ms windows, first 5 seconds):")
    win_size = int(0.05 * sr)  # 50ms
    hop = win_size // 2
    print(f"  {'Time':>8s}  {'Peak Freq':>10s}  {'2nd Freq':>10s}  {'3rd Freq':>10s}  {'Energy Spread':>14s}")
    
    for start in range(0, min(int(5 * sr), len(mono) - win_size), hop):
        chunk = mono[start:start+win_size]
        cfft = np.fft.rfft(chunk * np.hanning(win_size))
        cmag = np.abs(cfft)
        cfreqs = np.fft.rfftfreq(win_size, 1.0/sr)
        
        top3 = np.argsort(cmag[1:])[-3:][::-1] + 1
        
        # Energy spread: ratio of energy in top bin vs total
        total_e = np.sum(cmag[1:]**2)
        top_e = cmag[top3[0]]**2
        spread = top_e / total_e if total_e > 0 else 0
        
        t = start / sr
        print(f"  {t:7.3f}s  {cfreqs[top3[0]]:10.1f}  {cfreqs[top3[1]]:10.1f}  {cfreqs[top3[2]]:10.1f}  {spread:14.4f}")
    
    return mono, sr

print("Analyzing source and result files...")
src_data, src_sr = analyze(SRC, "SOURCE (input)")
res_data, res_sr = analyze(RES, "RESULT (AVA roundtrip)")

# Cross-correlation to find latency
print(f"\n{'='*70}")
print(f"  CROSS-CORRELATION ANALYSIS")
print(f"{'='*70}")

# Use first 5 seconds
n = min(len(src_data), len(res_data), 5 * src_sr)
src_chunk = src_data[:n]
res_chunk = res_data[:n]

corr = np.correlate(res_chunk, src_chunk[:src_sr], mode='full')  # 1s template
lag = np.argmax(np.abs(corr)) - len(src_chunk[:src_sr]) + 1
print(f"  Estimated latency: {lag} samples ({lag/src_sr*1000:.1f} ms)")

# After alignment, compare amplitude envelopes
if lag > 0 and lag < len(res_data) - n:
    aligned_res = res_data[lag:lag+n]
    aligned_src = src_data[:n]
    
    # Amplitude modulation analysis
    env_win = int(0.01 * src_sr)  # 10ms envelope
    src_env = np.array([np.sqrt(np.mean(aligned_src[j:j+env_win]**2)) 
                        for j in range(0, n-env_win, env_win)])
    res_env = np.array([np.sqrt(np.mean(aligned_res[j:j+env_win]**2)) 
                        for j in range(0, n-env_win, env_win)])
    
    if len(src_env) > 0 and len(res_env) > 0:
        min_len = min(len(src_env), len(res_env))
        ratio = res_env[:min_len] / (src_env[:min_len] + 1e-10)
        print(f"  Amplitude ratio (result/source): mean={np.mean(ratio):.4f}, std={np.std(ratio):.4f}")
        print(f"  Amplitude modulation depth: {(np.max(ratio) - np.min(ratio)):.4f}")
        print(f"  Max gain variation: {20*np.log10(np.max(ratio)/np.min(ratio)+1e-30):.2f} dB")
