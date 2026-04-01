"""
Targeted diagnostic: examine raw waveform shape to determine exact AM pattern.
If AM follows Hann window shape with period=4096 samples, it means only 1-of-4
OLA frames is contributing. Other patterns indicate different root causes.
"""
import numpy as np
import soundfile as sf

RESULT_PATH = r"build\Release\test_output\001_B_result_17746498694123570.wav"

data, sr = sf.read(RESULT_PATH)
if data.ndim > 1:
    data = data.mean(axis=1)

# Skip to steady-state region (5 seconds in)
start = 5 * sr
end = start + 2 * sr  # 2 seconds of data
signal = data[start:end]

print(f"Analyzing {len(signal)} samples from t=5s to t=7s (sr={sr})")

# === 1. Extract envelope at sample level ===
from scipy.signal import hilbert
analytic = hilbert(signal)
envelope = np.abs(analytic)

# Smooth with 1ms kernel
smooth_k = sr // 1000
kernel = np.ones(smooth_k) / smooth_k
env_smooth = np.convolve(envelope, kernel, mode='same')

# === 2. Autocorrelation of envelope to find AM period ===
env_demeaned = env_smooth - env_smooth.mean()
# Only compute up to 0.5s lag
max_lag = sr // 2
autocorr = np.correlate(env_demeaned[:max_lag*2], env_demeaned[:max_lag*2], mode='full')
autocorr = autocorr[len(autocorr)//2:]  # positive lags only
autocorr /= autocorr[0]  # normalize

# Find first peak after the initial decay
from scipy.signal import find_peaks
peaks, props = find_peaks(autocorr[100:], height=0.2, distance=200)
if len(peaks) > 0:
    am_period_samples = peaks[0] + 100
    am_period_ms = am_period_samples / sr * 1000
    am_freq = sr / am_period_samples
    print(f"\n=== AM Period Detection ===")
    print(f"  Dominant AM period: {am_period_samples} samples = {am_period_ms:.2f} ms")
    print(f"  AM frequency: {am_freq:.2f} Hz")
    print(f"  FFT size / sr = {4096/sr*1000:.2f} ms  (= {sr/4096:.2f} Hz)")
    print(f"  Hop size / sr = {1024/sr*1000:.2f} ms  (= {sr/1024:.2f} Hz)")
    print(f"  Ratio to FFT period: {am_period_samples/4096:.4f}")
    print(f"  Ratio to hop period: {am_period_samples/1024:.4f}")
else:
    print("No clear AM periodicity found")

# === 3. Examine exact envelope shape over one AM cycle ===
# Find 10 consecutive AM cycles using zero-crossings of demeaned envelope
env_for_shape = env_smooth[sr//4:sr//4+sr]  # start 0.25s in to avoid edge effects
env_dem = env_for_shape - env_for_shape.mean()
zero_cross = np.where(np.diff(np.sign(env_dem)))[0]

# Find rising zero crossings
rising = []
for zc in zero_cross:
    if env_dem[zc] < 0 and env_dem[min(zc+1, len(env_dem)-1)] >= 0:
        rising.append(zc)

if len(rising) >= 3:
    periods = np.diff(rising)
    mean_period = np.mean(periods[:10])
    print(f"\n=== AM Cycle Shape ===")
    print(f"  Mean AM cycle period: {mean_period:.1f} samples ({mean_period/sr*1000:.2f} ms)")
    
    # Average several cycles to get the mean AM shape
    cycle_len = int(mean_period)
    n_cycles_to_avg = min(20, len(rising)-1)
    cycles = []
    for i in range(n_cycles_to_avg):
        start_idx = rising[i]
        if start_idx + cycle_len <= len(env_for_shape):
            cycles.append(env_for_shape[start_idx:start_idx + cycle_len])
    
    if cycles:
        mean_shape = np.mean(cycles, axis=0)
        # Normalize to 0-1
        mean_shape_norm = (mean_shape - mean_shape.min()) / (mean_shape.max() - mean_shape.min() + 1e-20)
        
        # Compare with Hann window of same length
        hann = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(cycle_len) / cycle_len)
        
        # Correlation with Hann
        hann_corr = np.corrcoef(mean_shape_norm, hann)[0, 1]
        print(f"  Correlation with Hann window: {hann_corr:.4f}")
        
        # Compare with sum of 1,2,3,4 overlapping Hann windows
        for n_overlap in [1, 2, 3, 4]:
            # Simulate n_overlap Hann windows at hop intervals
            hop = cycle_len // 4
            composite = np.zeros(cycle_len)
            full_hann = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(4096) / 4096)
            for k in range(n_overlap):
                for s in range(cycle_len):
                    # Position within a Hann window
                    pos = (s + k * hop) % 4096
                    if pos < 4096:
                        composite[s] += full_hann[pos]
            # Normalize
            composite_norm = (composite - composite.min()) / (composite.max() - composite.min() + 1e-20)
            corr = np.corrcoef(mean_shape_norm, composite_norm[:cycle_len])[0, 1]
            print(f"  Correlation with {n_overlap}-frame OLA Hann: {corr:.4f}")
        
        # Show the shape as ASCII
        print(f"\n  Envelope shape (normalized, {cycle_len} samples):")
        n_display = 80
        step = max(1, cycle_len // n_display)
        for i in range(0, min(cycle_len, n_display * step), step):
            bar = '#' * int(mean_shape_norm[i] * 40)
            # Mark hop boundaries
            marker = ''
            for h in range(5):
                if abs(i - h * 1024) < step:
                    marker = f'  <-- hop boundary {h}'
            print(f"  {i:5d} ({i/sr*1000:6.2f}ms): {bar}{marker}")

# === 4. Examine raw samples around a discontinuity ===
print(f"\n=== Raw Samples Around Discontinuities ===")
diff2 = np.diff(np.diff(signal))
# Find the biggest discontinuity
worst_idx = np.argmax(np.abs(diff2))
worst_time = (start + worst_idx) / sr

print(f"  Worst discontinuity at sample {worst_idx} (t={worst_time:.4f}s in file)")
print(f"  |Δ²| = {np.abs(diff2[worst_idx]):.6f}")
print(f"\n  Raw samples around discontinuity:")
for i in range(max(0, worst_idx-10), min(len(signal)-1, worst_idx+11)):
    marker = " ***" if i == worst_idx or i == worst_idx+1 else ""
    d1 = signal[i+1]-signal[i] if i < len(signal)-1 else 0
    print(f"  [{i:7d}] {signal[i]:+.6f}  Δ1={d1:+.6f}{marker}")

# === 5. Check sample spacing at 1kHz — are there extra/missing samples? ===
print(f"\n=== Sample-Level Phase Coherence ===")
# For a perfect 1kHz at 48kHz, every 48 samples should look identical
# Extract 1000 cycles (48000 samples) and check phase drift 
segment = signal[:48000]
# Compute instantaneous phase via Hilbert
analytic_seg = hilbert(segment)
inst_phase = np.unwrap(np.angle(analytic_seg))
# Expected: linear with slope 2*pi*1000/48000 = 0.1309 rad/sample
expected_slope = 2 * np.pi * 1000 / sr
phase_error = inst_phase - expected_slope * np.arange(len(inst_phase)) - inst_phase[0]

print(f"  Phase error max:  {np.max(np.abs(phase_error)):.4f} rad ({np.max(np.abs(phase_error))/np.pi*180:.1f} deg)")
print(f"  Phase error std:  {np.std(phase_error):.4f} rad ({np.std(phase_error)/np.pi*180:.1f} deg)")

# Check if phase error correlates with Hann window position
if len(rising) >= 2 and am_period_samples > 0:
    # Phase error modulation at AM frequency
    phase_spectrum = np.abs(np.fft.rfft(phase_error[:am_period_samples*5]))
    phase_freqs = np.fft.rfftfreq(am_period_samples*5, 1/sr)
    am_bin = int(round(am_freq * am_period_samples * 5 / sr))
    nearby = phase_spectrum[max(0,am_bin-5):am_bin+6]
    print(f"  Phase error energy at AM freq ({am_freq:.1f} Hz): {np.max(nearby):.2f}")
    print(f"  Phase error energy at other freqs (mean): {np.mean(phase_spectrum[10:]):.2f}")

# === 6. Measure what fraction of time signal is "active" vs silent ===
print(f"\n=== Active vs Silent Analysis ===")
chunk_ms = 1  # 1ms chunks
chunk_samples = sr // 1000
n_chunks = len(signal) // chunk_samples
chunk_rms = np.array([
    np.sqrt(np.mean(signal[i*chunk_samples:(i+1)*chunk_samples]**2))
    for i in range(n_chunks)
])
active_threshold = chunk_rms.max() * 0.1  # 10% of max
active_chunks = np.sum(chunk_rms > active_threshold)
print(f"  Total 1ms chunks: {n_chunks}")
print(f"  Active chunks (>10% max): {active_chunks} ({active_chunks/n_chunks*100:.1f}%)")
print(f"  Silent chunks (<10% max): {n_chunks - active_chunks} ({(n_chunks-active_chunks)/n_chunks*100:.1f}%)")

duty_threshold = chunk_rms.max() * 0.5  # 50% of max
high_chunks = np.sum(chunk_rms > duty_threshold)
print(f"  High-energy chunks (>50% max): {high_chunks} ({high_chunks/n_chunks*100:.1f}%)")
