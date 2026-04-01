"""
Python simulation of the exact additive-synthesis OLA pipeline from SpectralProcessor.cu.
Recreates the kernel math + performOverlapAdd to find where the AM comes from.
"""
import numpy as np

# -- Parameters (match AVA 10.3) --
SR = 48000
FFT_SIZE = 4096
HOP_SIZE = 1024
NUM_BINS = FFT_SIZE // 2 + 1
FREQ = 1000.0  # 1kHz test tone
DURATION = 0.5  # seconds
AMPLITUDE = 0.3  # arbitrary decoded amplitude

# -- Setup --
n_hops = int(DURATION * SR / HOP_SIZE)
output_len = n_hops * HOP_SIZE + FFT_SIZE  # enough room
output_buffer = np.zeros(output_len)

# Synthesis window (same as SpectralProcessor)
hann = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(FFT_SIZE) / FFT_SIZE)
cola_factor = (FFT_SIZE / HOP_SIZE) * 0.375  # = 4 * 0.375 = 1.5
synthesis_window = hann / cola_factor

# Inverse normalization (1/fftSize)
inv_norm = 1.0 / FFT_SIZE

# OLA correction factor (from the kernel)
ola_correction = 0.75

# Phase accumulator for the 1kHz bin
target_bin = int(round(FREQ * FFT_SIZE / SR))  # bin 85
bin_freq = target_bin * SR / FFT_SIZE  # 996.09 Hz (bin center)
phase_accum = 0.0

# magMult for non-DC/Nyquist bins
mag_mult = 2.0

print(f"=== OLA Simulation ===")
print(f"  FFT: {FFT_SIZE}, Hop: {HOP_SIZE}, SR: {SR}")
print(f"  Target bin: {target_bin} ({bin_freq:.2f} Hz)")
print(f"  Amplitude: {AMPLITUDE}")
print(f"  OLA correction: {ola_correction}")
print(f"  COLA factor: {cola_factor}")
print(f"  Hops to simulate: {n_hops}")

for hop_idx in range(n_hops):
    # -- Additive synthesis kernel (for one bin) --
    fftSizeF = FFT_SIZE * ola_correction  # = 3072
    
    # Phase from accumulator
    phase = phase_accum
    
    # Advance accumulator for next frame
    phase_adv = 2.0 * np.pi * bin_freq * HOP_SIZE / SR
    phase_accum = (phase + phase_adv) % (2 * np.pi)
    
    # Generate one FFT-size block of cosine
    phase_inc = 2.0 * np.pi * bin_freq / SR
    n = np.arange(FFT_SIZE)
    sample_phase = phase + phase_inc * n
    s = np.cos(sample_phase)
    
    # Scale (same as kernel)
    left_amp = AMPLITUDE * mag_mult * 1.0 * fftSizeF  # pan=0 → all left, (1-pan)=1
    frame_output = s * left_amp
    
    # -- performOverlapAdd --
    write_pos = hop_idx * HOP_SIZE
    for i in range(FFT_SIZE):
        output_buffer[write_pos + i] += frame_output[i] * inv_norm * synthesis_window[i]

# -- Analysis --
# Skip first fftSize samples (buildup) and last fftSize (tail)
skip = FFT_SIZE
end = n_hops * HOP_SIZE
signal = output_buffer[skip:end]

print(f"\n=== Output Analysis ===")
print(f"  Signal length: {len(signal)} samples")
print(f"  Peak: {np.max(np.abs(signal)):.6f}")
print(f"  RMS:  {np.sqrt(np.mean(signal**2)):.6f}")

# Envelope
envelope = np.abs(signal)
# Smooth with 1ms
kernel = np.ones(48) / 48
env_smooth = np.convolve(envelope, kernel, mode='same')

print(f"  Envelope min: {env_smooth.min():.6f}")
print(f"  Envelope max: {env_smooth.max():.6f}")
print(f"  Envelope std: {env_smooth.std():.6f} ({env_smooth.std()/env_smooth.mean()*100:.2f}% of mean)")

am_depth = (env_smooth.max() - env_smooth.min()) / (env_smooth.max() + env_smooth.min())
print(f"  AM depth: {am_depth:.6f} ({am_depth*100:.4f}%)")

# Show envelope as ASCII
print(f"\n  Envelope over first 4 hop periods (ASCII):")
for i in range(0, min(4*HOP_SIZE, len(signal)), HOP_SIZE // 8):
    val = env_smooth[min(i, len(env_smooth)-1)]
    bar = '#' * int(val / (env_smooth.max() + 1e-10) * 50)
    hop_marker = " <-- hop" if i % HOP_SIZE == 0 else ""
    print(f"  {i:5d} ({i/SR*1000:6.2f}ms): {bar}{hop_marker}")

# === Now test WITHOUT OLA correction (olaCorrectionFactor = 1.0) ===
print(f"\n{'='*60}")
print(f"  TEST 2: Without OLA correction (factor = 1.0)")
print(f"{'='*60}")
output2 = np.zeros(output_len)
phase_accum2 = 0.0
for hop_idx in range(n_hops):
    fftSizeF = FFT_SIZE * 1.0  # NO correction
    phase = phase_accum2
    phase_adv = 2.0 * np.pi * bin_freq * HOP_SIZE / SR
    phase_accum2 = (phase + phase_adv) % (2 * np.pi)
    n = np.arange(FFT_SIZE)
    s = np.cos(phase + 2.0 * np.pi * bin_freq / SR * n)
    left_amp = AMPLITUDE * mag_mult * 1.0 * fftSizeF
    frame_output = s * left_amp
    write_pos = hop_idx * HOP_SIZE
    for i in range(FFT_SIZE):
        output2[write_pos + i] += frame_output[i] * inv_norm * synthesis_window[i]

signal2 = output2[skip:end]
env2 = np.convolve(np.abs(signal2), kernel, mode='same')
am2 = (env2.max() - env2.min()) / (env2.max() + env2.min())
print(f"  Peak: {np.max(np.abs(signal2)):.6f}")
print(f"  Envelope range: {env2.min():.6f} to {env2.max():.6f}")
print(f"  AM depth: {am2:.6f} ({am2*100:.4f}%)")

# === Test 3: What if synthesis window is just 1/colaFactor (no hann)? ===
print(f"\n{'='*60}")
print(f"  TEST 3: Flat synthesis window (1/colaFactor)")
print(f"{'='*60}")
output3 = np.zeros(output_len)
phase_accum3 = 0.0
flat_window = np.ones(FFT_SIZE) / cola_factor
for hop_idx in range(n_hops):
    fftSizeF = FFT_SIZE * 1.0
    phase = phase_accum3
    phase_adv = 2.0 * np.pi * bin_freq * HOP_SIZE / SR
    phase_accum3 = (phase + phase_adv) % (2 * np.pi)
    n = np.arange(FFT_SIZE)
    s = np.cos(phase + 2.0 * np.pi * bin_freq / SR * n)
    left_amp = AMPLITUDE * mag_mult * 1.0 * fftSizeF
    frame_output = s * left_amp
    write_pos = hop_idx * HOP_SIZE
    for i in range(FFT_SIZE):
        output3[write_pos + i] += frame_output[i] * inv_norm * flat_window[i]

signal3 = output3[skip:end]
env3 = np.convolve(np.abs(signal3), kernel, mode='same')
am3 = (env3.max() - env3.min()) / (env3.max() + env3.min())
print(f"  Peak: {np.max(np.abs(signal3)):.6f}")
print(f"  Envelope range: {env3.min():.6f} to {env3.max():.6f}")
print(f"  AM depth: {am3:.6f} ({am3*100:.4f}%)")

# === Understanding the issue ===
print(f"\n{'='*60}")
print(f"  DIAGNOSIS: Hann(w) * cos(θ) overlap-add analysis")
print(f"{'='*60}")
# For a single frequency, the OLA output at position p is:
# Σ_k [ cos(θ_p) × hann(p - k*hop) × invNorm × synthWindow(p - k*hop) ]
# = cos(θ_p) × Σ_k [ hann(p-k*hop)/colaFactor × invNorm ]
# With invNorm = 1/N:
# = cos(θ_p) × (1/N) × (1/colaFactor) × Σ_k hann(p-k*hop)²

# Wait — synthWindow = hann/colaFactor. So the per-sample factor is:
# frame[n] * (1/N) * (hann[n]/colaFactor)
# = (amplitude * 2 * N * correction * cos(...)) * (1/N) * (hann[n]/colaFactor)
# = amplitude * 2 * correction * cos(...) * hann[n] / colaFactor

# Summing over 4 overlapping frames at a given output position p:
# Σ_k amplitude * 2 * correction * cos(θ_p) * hann[n_k] / colaFactor
# = amplitude * 2 * correction / colaFactor * cos(θ_p) * Σ_k hann[n_k]

# For Hann at 75% overlap: Σ_k hann[n_k] = 2.0
# Final = amplitude * 2 * correction / colaFactor * cos(θ_p) * 2.0
# = amplitude * 2 * 0.75 / 1.5 * 2.0 * cos(θ_p) 
# = amplitude * 2.0 * cos(θ_p)

# BUT: synthWindow = hann/colaFactor, and we multiply by hann/colaFactor.
# The ACTUAL sum for additive synthesis (unwindowed input) is:
# Σ_k hann(n_k)/colaFactor = Σ_k hann(n_k) / 1.5 = 2.0 / 1.5 = 1.333

# And the kernel scaling is: amplitude * 2 * N * correction
# After OLA: amplitude * 2 * N * correction * (1/N) * (Σhann / colaFactor)
# = amplitude * 2 * correction * Σhann / colaFactor
# = amplitude * 2 * 0.75 * 2.0 / 1.5
# = amplitude * 2.0

# This should give constant amplitude = 2 * AMPLITUDE * cos(θ)
# Expected peak = 2 * 0.3 = 0.6 ✓

# But wait - the synthesis window is hann/colaFactor, which means the per-sample
# contribution has a hann factor. Even though the INPUT is unwindowed,
# performOverlapAdd multiplies by synthesisWindow which IS hann-shaped.
# So the per-frame contribution is cos(θ) × hann[n] × (stuff).
# The OLA sums 4 such contributions. If the cos(θ) is the SAME for all 4
# (which it should be for phase-coherent additive synthesis), the amplitude
# envelope is proportional to Σhann.
# For Hann at 75% overlap, Σhann = 2.0 (constant) ✓

# So the simulation should show constant envelope.
# If it doesn't, there's a bug in my simulation or the real code differs.

# Verify Σhann at every position:
overlay_sum = np.zeros(4 * HOP_SIZE)
for k in range(8):  # 8 overlapping frames
    for n in range(FFT_SIZE):
        pos = k * HOP_SIZE + n
        if 0 <= pos < len(overlay_sum):
            overlay_sum[pos] += hann[n]

# Show overlay sum in steady state (skip first and last FFT_SIZE)
steady = overlay_sum[FFT_SIZE:3*HOP_SIZE]
print(f"  Σhann steady-state min: {steady.min():.6f}")
print(f"  Σhann steady-state max: {steady.max():.6f}")
print(f"  Σhann is constant: {np.allclose(steady, steady[0], atol=1e-10)}")
