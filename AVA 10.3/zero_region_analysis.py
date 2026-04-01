"""
Zero-region analysis: determine exact pattern and cause of zero samples.
Check if zeros occur in WASAPI-buffer-sized blocks (output underrun) 
vs OLA-period blocks (synthesis failure).
"""
import numpy as np
import soundfile as sf

data, sr = sf.read(r"build\Release\test_output\001_B_result_17746498694123570.wav")
if data.ndim > 1:
    data = data.mean(axis=1)

# Skip first 3s
skip = 3 * sr
signal = data[skip:]
print(f"Analyzing {len(signal)} samples ({len(signal)/sr:.1f}s) after skipping {skip/sr}s\n")

# === Find zero regions (consecutive samples below threshold) ===
threshold = 0.001
is_zero = np.abs(signal) < threshold
transitions = np.diff(is_zero.astype(int))
# Start of zero regions (transition from non-zero to zero)
zero_starts = np.where(transitions == 1)[0] + 1
# End of zero regions (transition from zero to non-zero)
zero_ends = np.where(transitions == -1)[0] + 1

# Pair them up
if is_zero[0]:
    zero_starts = np.concatenate([[0], zero_starts])
if is_zero[-1]:
    zero_ends = np.concatenate([zero_ends, [len(signal)]])

n_regions = min(len(zero_starts), len(zero_ends))
print(f"=== Zero Regions (|sample| < {threshold}) ===")
print(f"  Total zero regions: {n_regions}")

# Collect statistics on zero region lengths
lengths = zero_ends[:n_regions] - zero_starts[:n_regions]
print(f"  Zero region length stats:")
print(f"    Mean: {np.mean(lengths):.1f} samples ({np.mean(lengths)/sr*1000:.2f} ms)")
print(f"    Std:  {np.std(lengths):.1f} samples")
print(f"    Min:  {np.min(lengths)} samples ({np.min(lengths)/sr*1000:.2f} ms)")
print(f"    Max:  {np.max(lengths)} samples ({np.max(lengths)/sr*1000:.2f} ms)")
print(f"    Median: {np.median(lengths):.0f} samples")

# Histogram of lengths
print(f"\n  Length distribution:")
for upper in [10, 50, 100, 200, 500, 1000, 1500, 2000, 3000, 4000, 5000]:
    count = np.sum(lengths <= upper) - np.sum(lengths <= (upper - (50 if upper > 50 else 10)))
    if count > 0:
        print(f"    {upper-50}-{upper}: {count} regions")

# More precisely: what are the most common lengths?
unique_lengths, counts = np.unique(lengths, return_counts=True)
sorted_idx = np.argsort(-counts)
print(f"\n  Most common zero region lengths:")
for i in sorted_idx[:20]:
    print(f"    {unique_lengths[i]} samples ({unique_lengths[i]/sr*1000:.2f} ms): {counts[i]}x")

# === Spacing between zero regions ===
if n_regions >= 2:
    spacings = zero_starts[1:n_regions] - zero_starts[:n_regions-1]
    print(f"\n=== Spacing Between Zero Regions ===")
    print(f"  Mean spacing: {np.mean(spacings):.1f} samples ({np.mean(spacings)/sr*1000:.2f} ms)")
    print(f"  Std:  {np.std(spacings):.1f} samples")
    print(f"  Ratio to FFT size (4096): {np.mean(spacings)/4096:.4f}")
    print(f"  Ratio to hop size (1024): {np.mean(spacings)/1024:.4f}")
    
    unique_spacings, sp_counts = np.unique(spacings, return_counts=True)
    sorted_sp = np.argsort(-sp_counts)
    print(f"\n  Most common spacings:")
    for i in sorted_sp[:15]:
        print(f"    {unique_spacings[i]} samples ({unique_spacings[i]/sr*1000:.2f} ms, "
              f"{unique_spacings[i]/1024:.2f} hops): {sp_counts[i]}x")

# === Check if zero starts align with hop boundaries ===
print(f"\n=== Alignment with OLA Boundaries ===")
hop = 1024
# Check alignment of zero starts with hop multiples (relative to first frame)
offsets_hop = zero_starts[:n_regions] % hop
unique_offsets, off_counts = np.unique(offsets_hop, return_counts=True)
sorted_off = np.argsort(-off_counts)
print(f"  Most common offsets from hop boundaries:")
for i in sorted_off[:10]:
    print(f"    offset {unique_offsets[i]}: {off_counts[i]}x "
          f"({off_counts[i]/n_regions*100:.1f}%)")

# === Non-zero regions: what do they look like? ===
non_zero_starts = zero_ends[:n_regions-1]
non_zero_ends = zero_starts[1:n_regions]
non_zero_lengths = non_zero_ends - non_zero_starts

print(f"\n=== Non-Zero (Active) Regions ===")
print(f"  Total active regions: {len(non_zero_lengths)}")
print(f"  Mean length: {np.mean(non_zero_lengths):.1f} samples ({np.mean(non_zero_lengths)/sr*1000:.2f} ms)")
print(f"  Std: {np.std(non_zero_lengths):.1f}")
print(f"  Min: {np.min(non_zero_lengths)} ({np.min(non_zero_lengths)/sr*1000:.2f} ms)")
print(f"  Max: {np.max(non_zero_lengths)} ({np.max(non_zero_lengths)/sr*1000:.2f} ms)")

# === Show a few zero→active→zero transitions in detail ===
print(f"\n=== Detailed Transitions (first 5 events after t=5s) ===")
offset_5s = 2 * sr  # 5s - 3s skip = 2s into analysis window
events_after_5s = [i for i in range(n_regions) if zero_starts[i] > offset_5s]
for ev_idx in events_after_5s[:5]:
    zs = zero_starts[ev_idx]
    ze = zero_ends[ev_idx]
    t_start = (zs + skip) / sr
    t_end = (ze + skip) / sr
    z_len = ze - zs
    
    # Show samples around the transition out of zero
    print(f"\n  --- Zero region at t={t_start:.4f}s to t={t_end:.4f}s ({z_len} samples) ---")
    print(f"  Exit from zero (first non-zero samples):")
    for j in range(max(0, ze-3), min(len(signal), ze+15)):
        marker = " <-- first non-zero" if j == ze else ""
        print(f"    [{j+skip:7d}] {signal[j]:+.6f}{marker}")
    
    # Show the peak amplitude of the active region
    if ev_idx < n_regions - 1:
        active_start = ze
        active_end = zero_starts[ev_idx + 1] if ev_idx + 1 < n_regions else len(signal)
        active_seg = signal[active_start:active_end]
        print(f"  Active region: {len(active_seg)} samples, "
              f"peak={np.max(np.abs(active_seg)):.6f}, "
              f"rms={np.sqrt(np.mean(active_seg**2)):.6f}")

# === Total duty cycle ===
total_zero = np.sum(lengths)
total_samples = len(signal)
print(f"\n=== Summary ===")
print(f"  Total samples: {total_samples}")
print(f"  Zero samples: {total_zero} ({total_zero/total_samples*100:.1f}%)")
print(f"  Active samples: {total_samples-total_zero} ({(total_samples-total_zero)/total_samples*100:.1f}%)")
print(f"  Zero regions: {n_regions}")
print(f"  Active regions: {len(non_zero_lengths)}")
print(f"  Expected WASAPI buffer sizes: 480 (10ms), 960 (20ms), 256, 128, 64...")
print(f"  Expected OLA periods: 1024 (hop), 4096 (FFT)")
