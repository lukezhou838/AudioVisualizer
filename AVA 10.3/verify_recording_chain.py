"""Verify recording chain integrity WITHOUT AVA.
Tests: 
  1. Generate 1kHz sine at 48kHz
  2. Play through Hi-Fi Cable Input -> Record from Hi-Fi Cable Output (DirectSound)
  3. Analyze recording for AM, silence gaps, discontinuities
If this test shows AM or silence, the problem is in the cables/recording, NOT in AVA.
"""
import sounddevice as sd
import numpy as np
import soundfile as sf
import time
import sys

SR = 48000
DURATION = 10  # seconds
FREQ = 1000
AMP = 0.5

def find_ds_device(name_must_contain, name_must_not_contain, kind):
    for i, d in enumerate(sd.query_devices()):
        hostapi = sd.query_hostapis(d['hostapi'])['name']
        if 'DirectSound' not in hostapi:
            continue
        nm = d['name'].lower()
        if name_must_contain.lower() in nm:
            if name_must_not_contain and name_must_not_contain.lower() in nm:
                continue
            if kind == 'output' and d['max_output_channels'] > 0:
                return i
            if kind == 'input' and d['max_input_channels'] > 0:
                return i
    raise RuntimeError(f'Not found: {name_must_contain}')

# Find Hi-Fi Cable devices (this is the OUTPUT side of AVA's chain)
try:
    hifi_out = find_ds_device('Hi-Fi Cable Input', '', 'output')
    hifi_in = find_ds_device('Hi-Fi Cable Output', '', 'input')
except RuntimeError as e:
    print(f"Device not found: {e}")
    sys.exit(1)

devs = sd.query_devices()
print(f"=== RECORDING CHAIN VERIFICATION (no AVA) ===")
print(f"Play  -> dev {hifi_out} ({devs[hifi_out]['name']})")
print(f"Record <- dev {hifi_in} ({devs[hifi_in]['name']})")
print(f"Signal: {FREQ}Hz sine, {AMP} amp, {DURATION}s @ {SR}Hz")
print()

# Generate test signal
n_samples = int(SR * DURATION)
t = np.arange(n_samples) / SR
signal = (AMP * np.sin(2 * np.pi * FREQ * t)).astype(np.float32)
# Stereo
stereo_signal = np.column_stack([signal, signal])

# Add 0.5s silence prefix + 1s tail
pre = int(0.5 * SR)
tail = int(1.0 * SR)
total = pre + n_samples + tail
padded = np.zeros((total, 2), dtype=np.float32)
padded[pre:pre + n_samples] = stereo_signal

rec = np.zeros((total, 2), dtype=np.float32)
ri = [0]
pi = [0]

def callback(indata, outdata, frames, time_info, status):
    if status:
        print(f"  stream status: {status}")
    n = min(frames, total - ri[0])
    rec[ri[0]:ri[0]+n] = indata[:n, :2]
    ri[0] += n
    np2 = min(frames, padded.shape[0] - pi[0])
    outdata[:np2] = padded[pi[0]:pi[0]+np2]
    outdata[np2:] = 0.0
    pi[0] += np2

print("Recording...")
with sd.Stream(samplerate=SR, blocksize=1024, device=(hifi_in, hifi_out),
               channels=(2, 2), dtype='float32', callback=callback):
    time.sleep(total / SR + 1.0)

recorded = rec[:ri[0], 0]  # Left channel
print(f"Recorded {ri[0]} samples ({ri[0]/SR:.2f}s)")
print()

# Save recording
sf.write('chain_test.wav', rec[:ri[0]], SR)
print("Saved: chain_test.wav")

# === ANALYSIS ===
print("\n=== ANALYSIS ===")

# Find signal region (where amplitude > 0.01)
env = np.abs(recorded)
# Simple moving average envelope
win = int(SR * 0.005)  # 5ms window
if len(env) > win:
    kernel = np.ones(win) / win
    smooth_env = np.convolve(env, kernel, mode='same')
else:
    smooth_env = env

signal_mask = smooth_env > 0.01
signal_start = np.argmax(signal_mask)
signal_end = len(signal_mask) - np.argmax(signal_mask[::-1])
print(f"Signal region: {signal_start/SR:.3f}s to {signal_end/SR:.3f}s "
      f"({(signal_end-signal_start)/SR:.3f}s)")

# Trim to signal region with small margin
margin = int(SR * 0.1)
seg = recorded[signal_start+margin:signal_end-margin]
print(f"Analysis segment: {len(seg)/SR:.3f}s ({len(seg)} samples)")

if len(seg) < SR:
    print("ERROR: Not enough recorded signal!")
    sys.exit(1)

# 1. Peak-to-peak
peak = np.max(np.abs(seg))
rms = np.sqrt(np.mean(seg**2))
print(f"\nPeak: {peak:.4f}  RMS: {rms:.6f}")

# 2. Hilbert envelope for AM analysis
from scipy.signal import hilbert
analytic = hilbert(seg)
envelope = np.abs(analytic)

env_mean = np.mean(envelope)
env_std = np.std(envelope)
env_min = np.min(envelope)
env_max = np.max(envelope)
am_depth = (env_max - env_min) / (env_max + env_min) * 100 if (env_max + env_min) > 0 else 0

print(f"\nEnvelope: mean={env_mean:.6f} std={env_std:.6f}")
print(f"  min={env_min:.6f} max={env_max:.6f}")
print(f"  AM depth: {am_depth:.1f}%")

# 3. Check for zero/silence gaps
silence_threshold = 0.001
silence_samples = np.sum(np.abs(seg) < silence_threshold)
silence_pct = silence_samples / len(seg) * 100
print(f"\nSilence (<{silence_threshold}): {silence_samples} samples ({silence_pct:.2f}%)")

# 4. Per-second analysis
print(f"\nPer-second breakdown:")
sec_len = SR
for sec in range(int(len(seg) / SR)):
    chunk = seg[sec*sec_len:(sec+1)*sec_len]
    c_peak = np.max(np.abs(chunk))
    c_rms = np.sqrt(np.mean(chunk**2))
    c_silence = np.sum(np.abs(chunk) < silence_threshold) / len(chunk) * 100
    c_env = np.abs(hilbert(chunk))
    c_am = (np.max(c_env) - np.min(c_env)) / (np.max(c_env) + np.min(c_env)) * 100
    print(f"  sec {sec}: peak={c_peak:.4f} rms={c_rms:.4f} silence={c_silence:.1f}% AM={c_am:.1f}%")

# 5. Discontinuity check
diff = np.abs(np.diff(seg))
threshold = 0.1
discontinuities = np.sum(diff > threshold)
print(f"\nDiscontinuities (|diff|>{threshold}): {discontinuities}")

# VERDICT
print(f"\n{'='*50}")
if am_depth < 10 and silence_pct < 1 and discontinuities < 50:
    print("CHAIN VERDICT: PASS - Recording chain is clean")
    print("Any AM/silence in AVA recordings is caused by AVA itself.")
else:
    print("CHAIN VERDICT: FAIL - Recording chain has issues!")
    if am_depth >= 10:
        print(f"  - AM depth {am_depth:.1f}% (should be <10%)")
    if silence_pct >= 1:
        print(f"  - Silence {silence_pct:.2f}% (should be <1%)")
    if discontinuities >= 50:
        print(f"  - {discontinuities} discontinuities (should be <50)")
    print("Fix the recording chain before debugging AVA further!")
