import numpy as np
from scipy.io import wavfile

sr1, d1 = wavfile.read('COMPLEX_AUDIO_TEST_original_audio.0.wav')
sr2, d2 = wavfile.read('COMPLEX_AUDIO_TEST_resynthesised_audio.0.wav')
d1f = d1.astype(np.float64) / (2**31)
d2f = d2.astype(np.float64) / (2**31)

print('=== RMS over time (0.5s windows, ch1) ===')
window = 22050
n_windows = min(len(d1f), len(d2f)) // window
hdr = f"{'Win':>4} {'Time':>6} {'Orig_RMS':>10} {'Resynth_RMS':>12} {'Ratio':>8} {'dB_diff':>10}"
print(hdr)
for i in range(n_windows):
    s = i * window
    e = s + window
    t = s / 44100.0
    rms_o = np.sqrt(np.mean(d1f[s:e, 0]**2))
    rms_r = np.sqrt(np.mean(d2f[s:e, 0]**2))
    ratio = rms_o / rms_r if rms_r > 1e-10 else float('inf')
    db = 20*np.log10(ratio) if 0 < ratio < float('inf') else float('inf')
    print(f'{i:>4} {t:>6.1f}s {rms_o:>10.6f} {rms_r:>12.6f} {ratio:>8.3f} {db:>10.2f}')

# Spectral comparison in bands over time
print()
print('=== SPECTRAL BAND ENERGY OVER TIME (dBFS) ===')
fft_size = 4096
hop = 1024
freqs = np.fft.rfftfreq(fft_size, 1/44100)
bands = [(20,100,'sub-bass'), (100,500,'bass'), (500,2000,'mid'), (2000,8000,'hi-mid'), (8000,20000,'high')]

n_frames = min(12, (min(len(d1f), len(d2f)) - fft_size) // hop)
for band_lo, band_hi, name in bands:
    mask = (freqs >= band_lo) & (freqs < band_hi)
    print(f'\n  {name} ({band_lo}-{band_hi}Hz):')
    hdr2 = f"  {'Frame':>5} {'Time':>6} {'Orig_dB':>10} {'Resynth_dB':>12} {'Diff_dB':>10}"
    print(hdr2)
    for fi in range(n_frames):
        s = fi * hop
        t = s / 44100.0
        orig_spec = np.abs(np.fft.rfft(d1f[s:s+fft_size, 0] * np.hanning(fft_size)))
        resynth_spec = np.abs(np.fft.rfft(d2f[s:s+fft_size, 0] * np.hanning(fft_size)))
        orig_band = 20*np.log10(np.mean(orig_spec[mask]) + 1e-30)
        resynth_band = 20*np.log10(np.mean(resynth_spec[mask]) + 1e-30)
        print(f'  {fi:>5} {t:>6.2f}s {orig_band:>10.2f} {resynth_band:>12.2f} {resynth_band-orig_band:>10.2f}')

# Cross-correlation with various delays
print()
print('=== CROSS-CORRELATION ANALYSIS ===')
ch1_orig = d1f[:, 0]
ch1_resynth = d2f[:, 0]
best_corr = -1
best_delay = 0
for delay_ms in np.arange(0, 100, 0.5):
    delay_samples = int(delay_ms * 44100 / 1000)
    if delay_samples > 0:
        a = ch1_orig[delay_samples:]
        b = ch1_resynth[:len(a)]
    else:
        a = ch1_orig
        b = ch1_resynth
    min_len = min(len(a), len(b))
    c = np.corrcoef(a[:min_len], b[:min_len])[0,1]
    if c > best_corr:
        best_corr = c
        best_delay = delay_ms
print(f'Best correlation: {best_corr:.6f} at delay {best_delay:.1f} ms ({int(best_delay*44.1)} samples)')

# Try that best delay
delay_samples = int(best_delay * 44100 / 1000)
if delay_samples > 0:
    aligned_orig = ch1_orig[delay_samples:]
    aligned_resynth = ch1_resynth[:len(aligned_orig)]
else:
    aligned_orig = ch1_orig
    aligned_resynth = ch1_resynth
min_len = min(len(aligned_orig), len(aligned_resynth))
aligned_orig = aligned_orig[:min_len]
aligned_resynth = aligned_resynth[:min_len]
diff = aligned_orig - aligned_resynth
snr = 10*np.log10(np.mean(aligned_orig**2) / (np.mean(diff**2) + 1e-30))
print(f'After alignment: SNR = {snr:.2f} dB')
print(f'After alignment: RMS diff = {np.sqrt(np.mean(diff**2)):.6f}')
print(f'After alignment: Correlation = {np.corrcoef(aligned_orig, aligned_resynth)[0,1]:.6f}')

# Check dropout locations
print()
print('=== DROPOUT ANALYSIS ===')
dropout_threshold = 0.001
for ch_name, ch_idx in [('Ch1', 0), ('Ch2', 1)]:
    resynth = d2f[:, ch_idx]
    # Find consecutive zero/near-zero regions
    near_zero = np.abs(resynth) < dropout_threshold
    transitions = np.diff(near_zero.astype(int))
    starts = np.where(transitions == 1)[0]
    ends = np.where(transitions == -1)[0]
    if near_zero[0]:
        starts = np.concatenate([[0], starts])
    if near_zero[-1]:
        ends = np.concatenate([ends, [len(near_zero)-1]])
    min_len_do = min(len(starts), len(ends))
    print(f'\n  {ch_name} dropouts (>{int(44100*0.005)} samples = >5ms):')
    count = 0
    for i in range(min_len_do):
        dur = ends[i] - starts[i]
        if dur > 44100 * 0.005:  # >5ms
            print(f'    {starts[i]/44100:.3f}s - {ends[i]/44100:.3f}s ({dur} samples = {dur/44100*1000:.1f}ms)')
            count += 1
            if count >= 15:
                break
    if count == 0:
        print(f'    None found')
