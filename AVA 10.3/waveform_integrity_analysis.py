"""
Deep waveform integrity analysis for 1kHz sine roundtrip.
Designed to detect: crackling, clicks, discontinuities, harmonic distortion,
amplitude modulation, frequency deviation, and any departure from a perfect sine.
"""

import numpy as np
import soundfile as sf
import sys
import os

# --- Config ---
RESULT_PATH = r"build\Release\test_output\001_B_result_17746498694123570.wav"
SOURCE_PATH = r"build\Release\test_output\001_A_source_17746498694123570.wav"
SKIP_SECONDS = 2.0   # skip startup
TAIL_SECONDS = 1.0   # skip tail

def load_mono(path, skip_s, tail_s):
    data, sr = sf.read(path)
    if data.ndim > 1:
        data = data.mean(axis=1)
    start = int(skip_s * sr)
    end = len(data) - int(tail_s * sr)
    return data[start:end], sr

def section_header(title):
    print(f"\n{'='*70}")
    print(f"  {title}")
    print(f"{'='*70}")

# ======================================================================
# ANALYSIS 1: Sample-level discontinuity detection (clicks/cracks)
# ======================================================================
def detect_discontinuities(signal, sr, name="signal"):
    section_header(f"ANALYSIS 1: Sample-Level Discontinuities ({name})")
    
    # First derivative (sample-to-sample difference)
    diff1 = np.diff(signal)
    # Second derivative (acceleration — spikes here = cracks)
    diff2 = np.diff(diff1)
    
    # For a pure sine at frequency f, the max expected |diff1| = 2*pi*f/sr * amplitude
    # and max |diff2| = (2*pi*f/sr)^2 * amplitude
    amp = np.max(np.abs(signal))
    freq_est = 1000.0  # expected 1kHz
    max_expected_diff1 = 2 * np.pi * freq_est / sr * amp * 1.2  # 20% margin
    max_expected_diff2 = (2 * np.pi * freq_est / sr) ** 2 * amp * 1.5  # 50% margin
    
    # Find anomalies
    anom_d1 = np.where(np.abs(diff1) > max_expected_diff1)[0]
    anom_d2 = np.where(np.abs(diff2) > max_expected_diff2)[0]
    
    print(f"  Signal length: {len(signal)} samples ({len(signal)/sr:.2f}s)")
    print(f"  Peak amplitude: {amp:.6f}")
    print(f"  Max expected |Δ1|: {max_expected_diff1:.6f}")
    print(f"  Actual    |Δ1| max: {np.max(np.abs(diff1)):.6f}  mean: {np.mean(np.abs(diff1)):.6f}")
    print(f"  Max expected |Δ2|: {max_expected_diff2:.6f}")
    print(f"  Actual    |Δ2| max: {np.max(np.abs(diff2)):.6f}  mean: {np.mean(np.abs(diff2)):.6f}")
    print(f"  1st-deriv anomalies (>expected): {len(anom_d1)}")
    print(f"  2nd-deriv anomalies (>expected): {len(anom_d2)}")
    
    # Cluster anomalies into events (within 50 samples = ~1ms)
    if len(anom_d2) > 0:
        events = []
        current_start = anom_d2[0]
        current_end = anom_d2[0]
        for idx in anom_d2[1:]:
            if idx - current_end <= 50:
                current_end = idx
            else:
                events.append((current_start, current_end))
                current_start = idx
                current_end = idx
        events.append((current_start, current_end))
        print(f"  Discontinuity EVENTS (clustered): {len(events)}")
        
        # Show first 20
        for i, (s, e) in enumerate(events[:20]):
            t = s / sr
            severity = np.max(np.abs(diff2[s:e+1]))
            print(f"    Event {i+1}: t={t:.4f}s  samples={s}-{e}  severity={severity:.6f}  ({severity/max_expected_diff2:.1f}x expected)")
        if len(events) > 20:
            print(f"    ... and {len(events)-20} more events")
        return events
    return []

# ======================================================================
# ANALYSIS 2: THD (Total Harmonic Distortion)
# ======================================================================
def measure_thd(signal, sr, fundamental_hz=1000):
    section_header("ANALYSIS 2: Total Harmonic Distortion (THD)")
    
    N = len(signal)
    # Window to reduce leakage
    window = np.hanning(N)
    windowed = signal * window
    spectrum = np.fft.rfft(windowed)
    magnitude = np.abs(spectrum) / (N/2)
    freqs = np.fft.rfftfreq(N, 1.0/sr)
    
    # Find fundamental bin
    fund_bin = int(round(fundamental_hz * N / sr))
    # Search in a small range around expected
    search_range = 10
    fund_region = magnitude[max(0,fund_bin-search_range):fund_bin+search_range]
    actual_fund_bin = np.argmax(fund_region) + max(0, fund_bin-search_range)
    fund_power = np.sum(magnitude[max(0,actual_fund_bin-3):actual_fund_bin+4]**2)
    
    print(f"  Fundamental: {freqs[actual_fund_bin]:.1f} Hz (bin {actual_fund_bin})")
    print(f"  Fundamental magnitude: {magnitude[actual_fund_bin]:.6f}")
    
    # Measure harmonics
    harmonic_power = 0.0
    print(f"  Harmonics:")
    for h in range(2, 25):  # up to 24th harmonic (24kHz)
        h_freq = fundamental_hz * h
        if h_freq >= sr/2:
            break
        h_bin = int(round(h_freq * N / sr))
        h_mag = np.max(magnitude[max(0,h_bin-3):h_bin+4])
        h_power = h_mag**2
        harmonic_power += h_power
        h_db = 20*np.log10(h_mag / magnitude[actual_fund_bin] + 1e-20)
        if h_db > -80:  # only show significant ones
            print(f"    H{h:2d} ({h_freq:6.0f} Hz): {h_db:+.1f} dB")
    
    thd = np.sqrt(harmonic_power / fund_power) * 100
    print(f"  THD: {thd:.4f}%")
    
    # Also measure noise floor (everything that isn't fundamental or harmonics)
    noise_mask = np.ones(len(magnitude), dtype=bool)
    for h in range(1, 25):
        h_freq = fundamental_hz * h
        if h_freq >= sr/2:
            break
        h_bin = int(round(h_freq * N / sr))
        noise_mask[max(0,h_bin-5):h_bin+6] = False
    noise_mask[:5] = False  # exclude DC
    noise_power = np.sum(magnitude[noise_mask]**2)
    thdn = np.sqrt((harmonic_power + noise_power) / fund_power) * 100
    print(f"  THD+N: {thdn:.4f}%")
    
    return thd, thdn

# ======================================================================
# ANALYSIS 3: Short-time amplitude envelope (fine-grained AM detection)
# ======================================================================
def amplitude_envelope_analysis(signal, sr):
    section_header("ANALYSIS 3: Fine-Grained Amplitude Envelope")
    
    # Compute instantaneous amplitude via Hilbert transform
    from scipy.signal import hilbert
    analytic = hilbert(signal)
    envelope = np.abs(analytic)
    
    # Smooth envelope slightly (5ms window) to get the AM envelope
    smooth_samples = int(0.005 * sr)
    kernel = np.ones(smooth_samples) / smooth_samples
    envelope_smooth = np.convolve(envelope, kernel, mode='same')
    
    # Statistics
    env_mean = envelope_smooth.mean()
    env_std = envelope_smooth.std()
    env_min = envelope_smooth.min()
    env_max = envelope_smooth.max()
    
    print(f"  Envelope mean:  {env_mean:.6f}")
    print(f"  Envelope std:   {env_std:.6f}  ({env_std/env_mean*100:.2f}% of mean)")
    print(f"  Envelope min:   {env_min:.6f}")
    print(f"  Envelope max:   {env_max:.6f}")
    print(f"  Envelope range: {env_max - env_min:.6f}  ({20*np.log10(env_max/(env_min+1e-20)):.2f} dB)")
    
    am_depth = (env_max - env_min) / (env_max + env_min)
    print(f"  AM depth:       {am_depth:.4f}  ({am_depth*100:.2f}%)")
    
    # Check for periodic AM (modulation spectrum)
    # Detrend and FFT the envelope
    env_detrended = envelope_smooth - env_mean
    env_spectrum = np.abs(np.fft.rfft(env_detrended))
    env_freqs = np.fft.rfftfreq(len(env_detrended), 1.0/sr)
    
    # Find dominant modulation frequency (exclude DC, look up to 200Hz)
    max_mod_bin = int(200 * len(env_detrended) / sr)
    if max_mod_bin > 2:
        mod_region = env_spectrum[2:max_mod_bin]
        mod_freqs_region = env_freqs[2:max_mod_bin]
        top_indices = np.argsort(mod_region)[-5:][::-1]
        print(f"  Top modulation frequencies:")
        for idx in top_indices:
            print(f"    {mod_freqs_region[idx]:.2f} Hz: magnitude {mod_region[idx]:.4f}")
    
    # Per-cycle amplitude (every ~48 samples for 1kHz at 48kHz)
    cycle_samples = int(sr / 1000.0)
    n_cycles = len(signal) // cycle_samples
    cycle_peaks = np.array([np.max(np.abs(signal[i*cycle_samples:(i+1)*cycle_samples])) for i in range(n_cycles)])
    
    print(f"\n  Per-cycle peak analysis ({n_cycles} cycles):")
    print(f"    Mean peak:  {cycle_peaks.mean():.6f}")
    print(f"    Std peak:   {cycle_peaks.std():.6f}  ({cycle_peaks.std()/cycle_peaks.mean()*100:.2f}%)")
    print(f"    Min peak:   {cycle_peaks.min():.6f}")
    print(f"    Max peak:   {cycle_peaks.max():.6f}")
    print(f"    Range dB:   {20*np.log10(cycle_peaks.max()/(cycle_peaks.min()+1e-20)):.2f} dB")
    
    # Find cycles with unusually low or high peaks
    low_thresh = cycle_peaks.mean() - 3 * cycle_peaks.std()
    high_thresh = cycle_peaks.mean() + 3 * cycle_peaks.std()
    low_cycles = np.where(cycle_peaks < low_thresh)[0]
    high_cycles = np.where(cycle_peaks > high_thresh)[0]
    print(f"    Outlier cycles (<3σ): {len(low_cycles)}")
    print(f"    Outlier cycles (>3σ): {len(high_cycles)}")
    
    return envelope_smooth, cycle_peaks

# ======================================================================
# ANALYSIS 4: Zero-crossing regularity
# ======================================================================
def zero_crossing_analysis(signal, sr, expected_freq=1000):
    section_header("ANALYSIS 4: Zero-Crossing Regularity")
    
    # Find zero crossings
    crossings = np.where(np.diff(np.sign(signal)))[0]
    
    if len(crossings) < 2:
        print("  No zero crossings found!")
        return
    
    # Half-period = distance between consecutive crossings
    half_periods = np.diff(crossings)
    expected_half_period = sr / (2 * expected_freq)
    
    # Convert to frequency
    instantaneous_freq = sr / (2.0 * half_periods)
    
    print(f"  Total zero crossings: {len(crossings)}")
    print(f"  Expected half-period: {expected_half_period:.2f} samples")
    print(f"  Actual half-period mean: {half_periods.mean():.4f}")
    print(f"  Actual half-period std:  {half_periods.std():.4f}")
    print(f"  Instantaneous freq mean: {instantaneous_freq.mean():.2f} Hz")
    print(f"  Instantaneous freq std:  {instantaneous_freq.std():.2f} Hz")
    print(f"  Instantaneous freq min:  {instantaneous_freq.min():.2f} Hz")
    print(f"  Instantaneous freq max:  {instantaneous_freq.max():.2f} Hz")
    
    # Flag irregular crossings (>5% deviation from expected)
    deviation = np.abs(half_periods - expected_half_period) / expected_half_period
    irregular = np.where(deviation > 0.05)[0]
    print(f"  Irregular crossings (>5% off): {len(irregular)} / {len(half_periods)}")
    
    very_irregular = np.where(deviation > 0.20)[0]
    print(f"  Very irregular (>20% off):     {len(very_irregular)} / {len(half_periods)}")
    
    if len(very_irregular) > 0:
        print(f"  First 20 very irregular crossings:")
        for idx in very_irregular[:20]:
            t = crossings[idx] / sr
            print(f"    t={t:.4f}s  half_period={half_periods[idx]} samples  freq={instantaneous_freq[idx]:.1f} Hz  dev={deviation[idx]*100:.1f}%")

# ======================================================================
# ANALYSIS 5: Sine-fit residual (how far from a perfect sine?)
# ======================================================================
def sine_fit_residual(signal, sr, expected_freq=1000):
    section_header("ANALYSIS 5: Sine-Fit Residual Analysis")
    
    # Fit a perfect sine to short segments and measure the residual
    segment_len = int(0.02 * sr)  # 20ms segments (~20 cycles)
    n_segments = len(signal) // segment_len
    
    residuals_rms = []
    residuals_peak = []
    segment_snr = []
    
    for i in range(n_segments):
        seg = signal[i*segment_len:(i+1)*segment_len]
        t = np.arange(len(seg)) / sr
        
        # Simple sine fit: find amplitude and phase via correlation
        # y(t) = A*sin(2*pi*f*t + phi) = A*cos(phi)*sin(2*pi*f*t) + A*sin(phi)*cos(2*pi*f*t)
        sin_ref = np.sin(2 * np.pi * expected_freq * t)
        cos_ref = np.cos(2 * np.pi * expected_freq * t)
        
        a = 2 * np.mean(seg * sin_ref)
        b = 2 * np.mean(seg * cos_ref)
        
        fitted = a * sin_ref + b * cos_ref
        residual = seg - fitted
        
        res_rms = np.sqrt(np.mean(residual**2))
        res_peak = np.max(np.abs(residual))
        sig_rms = np.sqrt(np.mean(seg**2))
        
        residuals_rms.append(res_rms)
        residuals_peak.append(res_peak)
        if sig_rms > 1e-6:
            segment_snr.append(20 * np.log10(sig_rms / (res_rms + 1e-20)))
    
    residuals_rms = np.array(residuals_rms)
    residuals_peak = np.array(residuals_peak)
    segment_snr = np.array(segment_snr)
    
    print(f"  Segments analyzed: {n_segments} (20ms each)")
    print(f"  Residual RMS mean:  {residuals_rms.mean():.6f}")
    print(f"  Residual RMS max:   {residuals_rms.max():.6f}")
    print(f"  Residual peak mean: {residuals_peak.mean():.6f}")
    print(f"  Residual peak max:  {residuals_peak.max():.6f}")
    print(f"  SNR mean:  {segment_snr.mean():.1f} dB")
    print(f"  SNR min:   {segment_snr.min():.1f} dB")
    print(f"  SNR max:   {segment_snr.max():.1f} dB")
    
    # Find worst segments
    worst_indices = np.argsort(residuals_rms)[-10:][::-1]
    print(f"\n  Worst 10 segments:")
    for idx in worst_indices:
        t = idx * segment_len / sr
        print(f"    t={t:.2f}s  residual_rms={residuals_rms[idx]:.6f}  peak={residuals_peak[idx]:.6f}  SNR={segment_snr[idx]:.1f}dB")
    
    return residuals_rms, residuals_peak

# ======================================================================
# ANALYSIS 6: Overlap-Add boundary detection
# ======================================================================
def ola_boundary_analysis(signal, sr, hop_size=1024):
    section_header("ANALYSIS 6: OLA Boundary Artifact Detection")
    
    # The OLA process uses hop=1024 at 48kHz. 
    # If there are discontinuities at hop boundaries, we'll see them in the diff.
    diff2 = np.diff(np.diff(signal))
    
    # Sample every hop boundary
    n_hops = len(signal) // hop_size
    boundary_severity = []
    non_boundary_severity = []
    
    for h in range(1, n_hops):
        boundary_idx = h * hop_size
        if boundary_idx + 2 >= len(diff2):
            break
        # Check a window of ±3 samples around the boundary
        region = diff2[max(0, boundary_idx-3):boundary_idx+4]
        boundary_severity.append(np.max(np.abs(region)))
        
        # Compare with mid-hop region
        mid_idx = h * hop_size + hop_size // 2
        if mid_idx + 3 < len(diff2):
            mid_region = diff2[mid_idx-3:mid_idx+4]
            non_boundary_severity.append(np.max(np.abs(mid_region)))
    
    boundary_severity = np.array(boundary_severity)
    non_boundary_severity = np.array(non_boundary_severity)
    
    print(f"  Hop size: {hop_size} samples ({hop_size/sr*1000:.1f}ms)")
    print(f"  Number of hop boundaries checked: {len(boundary_severity)}")
    print(f"  Boundary |Δ²| mean:     {boundary_severity.mean():.6f}")
    print(f"  Boundary |Δ²| max:      {boundary_severity.max():.6f}")
    print(f"  Non-boundary |Δ²| mean: {non_boundary_severity.mean():.6f}")
    print(f"  Non-boundary |Δ²| max:  {non_boundary_severity.max():.6f}")
    
    ratio = boundary_severity.mean() / (non_boundary_severity.mean() + 1e-20)
    print(f"  Boundary/non-boundary ratio: {ratio:.2f}x")
    
    if ratio > 1.5:
        print(f"  *** OLA BOUNDARY ARTIFACTS DETECTED (ratio > 1.5) ***")
    
    # Find worst boundaries
    worst_idx = np.argsort(boundary_severity)[-10:][::-1]
    print(f"\n  Worst 10 hop boundaries:")
    for idx in worst_idx:
        t = (idx + 1) * hop_size / sr
        print(f"    Hop {idx+1}: t={t:.4f}s  severity={boundary_severity[idx]:.6f}")

# ======================================================================
# ANALYSIS 7: Spectrogram-based artifact detection
# ======================================================================
def spectral_artifact_analysis(signal, sr, fft_size=4096, hop=512):
    section_header("ANALYSIS 7: Short-Time Spectral Analysis")
    
    from scipy.signal import stft
    f, t, Zxx = stft(signal, sr, nperseg=fft_size, noverlap=fft_size-hop, window='hann')
    magnitude = np.abs(Zxx)
    
    # For each time frame, what percentage of energy is in the 1kHz fundamental?
    fund_bin = int(round(1000 * fft_size / sr))
    fund_region = slice(max(0, fund_bin-2), fund_bin+3)
    
    fund_energy = np.sum(magnitude[fund_region, :]**2, axis=0)
    total_energy = np.sum(magnitude**2, axis=0)
    
    purity = fund_energy / (total_energy + 1e-20)
    
    print(f"  STFT frames: {len(t)}")
    print(f"  Spectral purity (energy in 1kHz ± 2 bins):")
    print(f"    Mean:  {purity.mean()*100:.2f}%")
    print(f"    Min:   {purity.min()*100:.2f}%")
    print(f"    Max:   {purity.max()*100:.2f}%")
    print(f"    Std:   {purity.std()*100:.4f}%")
    
    # Find frames with worst purity
    worst_frames = np.argsort(purity)[:10]
    print(f"\n  Worst 10 frames (most impure):")
    for idx in worst_frames:
        print(f"    t={t[idx]:.4f}s  purity={purity[idx]*100:.2f}%  total_energy={total_energy[idx]:.4f}")
    
    # Measure energy in frequency bands that should be silent
    # DC to 500Hz
    low_energy = np.sum(magnitude[:int(500*fft_size/sr), :]**2, axis=0)
    # 1.5kHz to Nyquist  
    high_energy = np.sum(magnitude[int(1500*fft_size/sr):, :]**2, axis=0)
    
    print(f"\n  Energy in 'should-be-silent' bands:")
    print(f"    DC-500Hz mean:       {np.sqrt(low_energy.mean()):.6f}")
    print(f"    1.5kHz-Nyquist mean: {np.sqrt(high_energy.mean()):.6f}")
    print(f"    Fundamental mean:    {np.sqrt(fund_energy.mean()):.6f}")
    
    spurious_ratio = (low_energy.mean() + high_energy.mean()) / (fund_energy.mean() + 1e-20)
    print(f"    Spurious/fundamental ratio: {spurious_ratio:.6f} ({10*np.log10(spurious_ratio+1e-20):.1f} dB)")

# ======================================================================
# ANALYSIS 8: Waveform shape comparison (overlay cycles)
# ======================================================================
def cycle_shape_analysis(signal, sr, expected_freq=1000):
    section_header("ANALYSIS 8: Cycle-by-Cycle Shape Consistency")
    
    cycle_len = int(sr / expected_freq)  # 48 samples
    n_cycles = len(signal) // cycle_len
    
    # Extract all cycles
    cycles = np.array([signal[i*cycle_len:(i+1)*cycle_len] for i in range(n_cycles)])
    
    # Compute mean cycle shape
    mean_cycle = cycles.mean(axis=0)
    
    # Measure deviation of each cycle from the mean
    deviations = np.sqrt(np.mean((cycles - mean_cycle)**2, axis=1))
    
    print(f"  Cycle length: {cycle_len} samples")
    print(f"  Total cycles: {n_cycles}")
    print(f"  Mean cycle deviation RMS: {deviations.mean():.6f}")
    print(f"  Max cycle deviation RMS:  {deviations.max():.6f}")
    print(f"  Std cycle deviation:      {deviations.std():.6f}")
    
    # Find clusters of bad cycles
    bad_threshold = deviations.mean() + 3 * deviations.std()
    bad_cycles = np.where(deviations > bad_threshold)[0]
    print(f"  Outlier cycles (>3σ): {len(bad_cycles)} / {n_cycles}")
    
    # Show distribution of deviations in histogram form
    print(f"\n  Deviation distribution:")
    percentiles = [50, 75, 90, 95, 99, 99.9, 100]
    for p in percentiles:
        val = np.percentile(deviations, p)
        print(f"    {p:6.1f}th percentile: {val:.6f}")
    
    # Check every 1000 cycles for trend
    print(f"\n  Deviation over time (every 1000 cycles = 1s):")
    for i in range(0, n_cycles, 1000):
        chunk = deviations[i:i+1000]
        t = i * cycle_len / sr
        print(f"    t={t:5.1f}s  mean_dev={chunk.mean():.6f}  max_dev={chunk.max():.6f}")

# ======================================================================
# ANALYSIS 9: Direct sample-level comparison with perfect reference
# ======================================================================
def perfect_reference_comparison(signal, sr, expected_freq=1000):
    section_header("ANALYSIS 9: Comparison with Perfect Synthetic Sine")
    
    N = len(signal)
    t = np.arange(N) / sr
    
    # Fit amplitude and phase of the best-fit sine
    sin_ref = np.sin(2 * np.pi * expected_freq * t)
    cos_ref = np.cos(2 * np.pi * expected_freq * t)
    
    a = 2 * np.mean(signal * sin_ref)
    b = 2 * np.mean(signal * cos_ref)
    
    amplitude = np.sqrt(a**2 + b**2)
    phase = np.arctan2(b, a)
    
    perfect = amplitude * np.sin(2 * np.pi * expected_freq * t + phase)
    error = signal - perfect
    
    error_rms = np.sqrt(np.mean(error**2))
    signal_rms = np.sqrt(np.mean(signal**2))
    snr = 20 * np.log10(signal_rms / (error_rms + 1e-20))
    
    print(f"  Best-fit amplitude: {amplitude:.6f}")
    print(f"  Best-fit phase: {phase:.4f} rad")
    print(f"  Error RMS: {error_rms:.6f}")
    print(f"  Signal RMS: {signal_rms:.6f}")
    print(f"  SNR: {snr:.1f} dB")
    print(f"  Error peak: {np.max(np.abs(error)):.6f}")
    print(f"  Error/signal ratio: {error_rms/signal_rms*100:.2f}%")
    
    # Analyze the error signal itself
    # Is it noise? Is it periodic? What frequency content does it have?
    error_spectrum = np.abs(np.fft.rfft(error * np.hanning(N)))
    error_freqs = np.fft.rfftfreq(N, 1.0/sr)
    
    # Find peaks in error spectrum
    from scipy.signal import find_peaks
    peaks, props = find_peaks(error_spectrum, height=np.max(error_spectrum)*0.05)
    
    print(f"\n  Error signal spectral peaks (>5% of max):")
    if len(peaks) > 0:
        sorted_peaks = peaks[np.argsort(error_spectrum[peaks])[::-1]]
        for pk in sorted_peaks[:15]:
            print(f"    {error_freqs[pk]:.1f} Hz: {error_spectrum[pk]:.6f}")

# ======================================================================
# MAIN
# ======================================================================
if __name__ == "__main__":
    print("Loading audio files...")
    result, sr = load_mono(RESULT_PATH, SKIP_SECONDS, TAIL_SECONDS)
    source, sr_s = load_mono(SOURCE_PATH, SKIP_SECONDS, TAIL_SECONDS)
    
    print(f"Source: {len(source)} samples at {sr_s} Hz")
    print(f"Result: {len(result)} samples at {sr} Hz")
    
    # Run all analyses on RESULT
    print(f"\n{'#'*70}")
    print(f"  RESULT FILE ANALYSIS")
    print(f"{'#'*70}")
    
    events = detect_discontinuities(result, sr, "RESULT")
    thd, thdn = measure_thd(result, sr)
    envelope, cycle_peaks = amplitude_envelope_analysis(result, sr)
    zero_crossing_analysis(result, sr)
    sine_fit_residual(result, sr)
    ola_boundary_analysis(result, sr, hop_size=1024)
    spectral_artifact_analysis(result, sr)
    cycle_shape_analysis(result, sr)
    perfect_reference_comparison(result, sr)
    
    # Also analyze SOURCE for reference
    print(f"\n{'#'*70}")
    print(f"  SOURCE FILE ANALYSIS (reference)")
    print(f"{'#'*70}")
    
    detect_discontinuities(source, sr_s, "SOURCE")
    measure_thd(source, sr_s)
    
    # Quick source sine-fit
    N = len(source)
    t = np.arange(N) / sr_s
    sin_ref = np.sin(2 * np.pi * 1000 * t)
    cos_ref = np.cos(2 * np.pi * 1000 * t)
    a = 2 * np.mean(source * sin_ref)
    b = 2 * np.mean(source * cos_ref)
    perfect = a * sin_ref + b * cos_ref
    error = source - perfect
    src_snr = 20 * np.log10(np.sqrt(np.mean(source**2)) / (np.sqrt(np.mean(error**2)) + 1e-20))
    print(f"\n  Source SNR vs perfect sine: {src_snr:.1f} dB")
    
    # ============================================================
    # SUMMARY VERDICT
    # ============================================================
    section_header("SUMMARY VERDICT")
    print(f"  THD:            {thd:.4f}%")
    print(f"  THD+N:          {thdn:.4f}%")
    print(f"  Discontinuity events: {len(events)}")
    print(f"  AM depth:       {(cycle_peaks.max()-cycle_peaks.min())/(cycle_peaks.max()+cycle_peaks.min())*100:.2f}%")
    print(f"  Cycle peak range: {20*np.log10(cycle_peaks.max()/(cycle_peaks.min()+1e-20)):.2f} dB")
    
    # Verdict
    issues = []
    if thd > 1.0:
        issues.append(f"HIGH THD ({thd:.2f}%)")
    if thdn > 5.0:
        issues.append(f"HIGH THD+N ({thdn:.2f}%)")
    if len(events) > 10:
        issues.append(f"DISCONTINUITIES ({len(events)} events)")
    am_pct = (cycle_peaks.max()-cycle_peaks.min())/(cycle_peaks.max()+cycle_peaks.min())*100
    if am_pct > 5:
        issues.append(f"AMPLITUDE MODULATION ({am_pct:.1f}%)")
    
    if issues:
        print(f"\n  VERDICT: FAIL")
        for iss in issues:
            print(f"    - {iss}")
    else:
        print(f"\n  VERDICT: PASS")
