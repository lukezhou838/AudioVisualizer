"""
Generate 48kHz test audio files with descriptive names matching the existing naming
convention (e.g. Sine440Hz_original.wav).  Overwrites existing 44.1kHz versions.

Output: build/Release/test_output/<Name>_original.wav
Format: 48000 Hz, stereo, 32-bit float
"""
import os
import struct
import numpy as np

SR = 48000
DUR = 60.0
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       "build", "Release", "test_output")


def write_wav_f32(path, data, sr=SR):
    """Write stereo 32-bit float WAV. data shape: (N, 2)."""
    if data.ndim == 1:
        data = np.column_stack((data, data))
    data = data.astype(np.float32)
    n_frames = data.shape[0]
    n_channels = data.shape[1]
    bytes_per_sample = 4
    data_size = n_frames * n_channels * bytes_per_sample

    with open(path, 'wb') as f:
        # RIFF header
        f.write(b'RIFF')
        f.write(struct.pack('<I', 36 + data_size))
        f.write(b'WAVE')
        # fmt chunk
        f.write(b'fmt ')
        f.write(struct.pack('<I', 16))  # chunk size
        f.write(struct.pack('<H', 3))   # IEEE float
        f.write(struct.pack('<H', n_channels))
        f.write(struct.pack('<I', sr))
        f.write(struct.pack('<I', sr * n_channels * bytes_per_sample))
        f.write(struct.pack('<H', n_channels * bytes_per_sample))
        f.write(struct.pack('<H', 32))
        # data chunk
        f.write(b'data')
        f.write(struct.pack('<I', data_size))
        f.write(data.tobytes())


def stereo(mono):
    return np.column_stack((mono, mono)).astype(np.float32)


def sine(freq, amp=0.8, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    return stereo((amp * np.sin(2 * np.pi * freq * t)).astype(np.float32))


def sine_sweep(f0, f1, amp=0.8, dur=DUR):
    n = int(dur * SR)
    t = np.arange(n) / SR
    phase = 2 * np.pi * f0 * dur / np.log(f1 / f0) * (np.exp(t / dur * np.log(f1 / f0)) - 1)
    return stereo((amp * np.sin(phase)).astype(np.float32))


def impulse(amp=0.9, dur=DUR):
    n = int(dur * SR)
    mono = np.zeros(n, dtype=np.float32)
    mono[int(0.5 * SR)] = amp
    return stereo(mono)


def click_track(amp=0.8, clicks_per_sec=4, dur=DUR):
    n = int(dur * SR)
    mono = np.zeros(n, dtype=np.float32)
    period = int(SR / clicks_per_sec)
    for i in range(0, n, period):
        end = min(i + 48, n)
        mono[i:end] = amp * (1 - np.arange(end - i) / 48.0).astype(np.float32)
    return stereo(mono)


def pink_noise(amp=0.7, dur=DUR):
    n = int(dur * SR)
    rng = np.random.default_rng(42)
    rows = 16
    state = np.zeros(rows)
    running_sum = 0.0
    out = np.zeros(n, dtype=np.float32)
    for i in range(n):
        idx = i
        for r in range(rows):
            if idx & 1:
                running_sum -= state[r]
                state[r] = rng.uniform(-1, 1)
                running_sum += state[r]
            idx >>= 1
            if idx == 0:
                break
        out[i] = (running_sum / rows + rng.uniform(-1, 1) / rows)
    mx = np.max(np.abs(out))
    if mx > 0:
        out *= amp / mx
    return stereo(out)


def white_noise(amp=0.5, dur=DUR):
    rng = np.random.default_rng(123)
    mono = (amp * rng.uniform(-1, 1, int(dur * SR))).astype(np.float32)
    return stereo(mono)


def multi_tone(freqs, amp=0.5, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for f in freqs:
        mono += np.sin(2 * np.pi * f * t)
    mono *= amp / len(freqs)
    return stereo(mono.astype(np.float32))


def stereo_test(amp=0.7, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    left = (amp * np.sin(2 * np.pi * 440 * t)).astype(np.float32)
    right = (amp * np.sin(2 * np.pi * 880 * t)).astype(np.float32)
    return np.column_stack((left, right)).astype(np.float32)


def dynamic_range(freq=1000, amp=0.8, dur=DUR):
    n = int(dur * SR)
    t = np.arange(n) / SR
    fade_in = np.clip(t / 2.0, 0, 1)
    fade_out = np.clip((dur - t) / 2.0, 0, 1)
    env = fade_in * fade_out
    mono = (amp * env * np.sin(2 * np.pi * freq * t)).astype(np.float32)
    return stereo(mono)


def square_wave(freq, amp=0.7, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for k in range(1, 100, 2):
        if k * freq > SR / 2:
            break
        mono += np.sin(2 * np.pi * k * freq * t) / k
    mono *= amp * 4 / np.pi
    return stereo(mono.astype(np.float32))


def sawtooth_wave(freq, amp=0.7, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for k in range(1, 200):
        if k * freq > SR / 2:
            break
        sign = (-1) ** (k + 1)
        mono += sign * np.sin(2 * np.pi * k * freq * t) / k
    mono *= amp * 2 / np.pi
    return stereo(mono.astype(np.float32))


def triangle_wave(freq, amp=0.7, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for k in range(0, 50):
        n_harm = 2 * k + 1
        if n_harm * freq > SR / 2:
            break
        mono += ((-1) ** k) * np.sin(2 * np.pi * n_harm * freq * t) / (n_harm * n_harm)
    mono *= amp * 8 / (np.pi * np.pi)
    return stereo(mono.astype(np.float32))


def am_modulated(carrier, mod_freq, amp=0.8, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    envelope = 1.0 + 0.8 * np.sin(2 * np.pi * mod_freq * t)
    mono = (amp * envelope * np.sin(2 * np.pi * carrier * t)).astype(np.float32)
    return stereo(mono)


def fm_modulated(carrier, mod_freq, amp=0.8, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    mod_index = 3.0
    phase = 2 * np.pi * carrier * t + mod_index * np.sin(2 * np.pi * mod_freq * t)
    mono = (amp * np.sin(phase)).astype(np.float32)
    return stereo(mono)


def harmonic_series(fundamental, amp=0.7, dur=DUR):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for k in range(1, 21):
        if k * fundamental > SR / 2:
            break
        gain = 10 ** (-3.0 * (k - 1) / 20.0)
        mono += gain * np.sin(2 * np.pi * k * fundamental * t)
    mx = np.max(np.abs(mono))
    if mx > 0:
        mono *= amp / mx
    return stereo(mono.astype(np.float32))


def major_chord(root, amp=0.7, dur=DUR):
    freqs = [root, root * 5 / 4, root * 3 / 2]
    return multi_tone(freqs, amp, dur)


def formant_vowel(f0, vowel_idx, amp=0.7, dur=DUR):
    vowel_formants = [
        [800, 1150, 2900],   # 'ah'
        [400, 1600, 2700],   # 'eh'
        [350, 2300, 3000],   # 'ee'
        [450, 800, 2830],    # 'oh'
        [325, 700, 2530],    # 'oo'
    ]
    formants = vowel_formants[int(vowel_idx) % 5]
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for ffreq in formants:
        bw = ffreq * 0.1
        for k in range(1, 40):
            fk = k * f0
            if fk > SR / 2:
                break
            gain = 1.0 / (1.0 + ((fk - ffreq) / bw) ** 2)
            mono += gain * np.sin(2 * np.pi * fk * t) / k
    mx = np.max(np.abs(mono))
    if mx > 0:
        mono *= amp / mx
    return stereo(mono.astype(np.float32))


def drum_pattern(bpm, amp=0.8, dur=DUR):
    n = int(dur * SR)
    mono = np.zeros(n, dtype=np.float32)
    beat_samples = int(60.0 / bpm * SR)
    rng = np.random.default_rng(77)
    for beat in range(int(dur * bpm / 60)):
        pos = beat * beat_samples
        if pos >= n:
            break
        if beat % 4 in (0, 2):
            kick_len = min(int(0.15 * SR), n - pos)
            t = np.arange(kick_len) / SR
            env = np.exp(-t * 20)
            mono[pos:pos + kick_len] += (amp * env * np.sin(2 * np.pi * 60 * t)).astype(np.float32)
        if beat % 4 in (1, 3):
            snare_len = min(int(0.08 * SR), n - pos)
            t = np.arange(snare_len) / SR
            env = np.exp(-t * 30)
            mono[pos:pos + snare_len] += (amp * 0.6 * env * rng.uniform(-1, 1, snare_len)).astype(np.float32)
        if beat % 2 == 0:
            hh_len = min(int(0.02 * SR), n - pos)
            t = np.arange(hh_len) / SR
            env = np.exp(-t * 80)
            mono[pos:pos + hh_len] += (amp * 0.3 * env * rng.uniform(-1, 1, hh_len)).astype(np.float32)
    return stereo(mono)


def bass_line(base_freq, amp=0.8, dur=DUR):
    n = int(dur * SR)
    pattern = [1.0, 1.0, 1.5, 4 / 3]
    note_dur = 0.5
    mono = np.zeros(n, dtype=np.float32)
    for i in range(int(dur / note_dur)):
        start = int(i * note_dur * SR)
        end = min(start + int(note_dur * SR), n)
        freq = base_freq * pattern[i % len(pattern)]
        t = np.arange(end - start) / SR
        env = np.exp(-t * 2)
        mono[start:end] += (amp * env * np.sin(2 * np.pi * freq * t)).astype(np.float32)
    return stereo(mono)


def pad_texture(base_freq, amp=0.6, dur=DUR):
    n = int(dur * SR)
    t = np.arange(n) / SR
    mono = np.zeros(n, dtype=np.float64)
    detune = [0.98, 0.99, 1.0, 1.01, 1.02]
    for d in detune:
        mono += np.sin(2 * np.pi * base_freq * d * t)
        mono += 0.5 * np.sin(2 * np.pi * base_freq * 2 * d * t)
    mx = np.max(np.abs(mono))
    if mx > 0:
        mono *= amp / mx
    return stereo(mono.astype(np.float32))


# Name → generator, matching existing *_original.wav naming convention
TEST_SIGNALS = {
    "1kHzReference":    lambda: sine(1000, 0.707),
    "SineSweep":        lambda: sine_sweep(20, 20000),
    "ImpulseResponse":  lambda: impulse(),
    "ClickTrack":       lambda: click_track(),
    "PinkNoise":        lambda: pink_noise(),
    "MultiTone":        lambda: multi_tone([100, 440, 1000, 5000, 10000]),
    "StereoImaging":    lambda: stereo_test(),
    "DynamicRange":     lambda: dynamic_range(),
    "HSVRoundtrip":     lambda: sine_sweep(100, 10000, 0.7),
    "Sine100Hz":        lambda: sine(100),
    "Sine440Hz":        lambda: sine(440),
    "Sine5kHz":         lambda: sine(5000),
    "Sine10kHz":        lambda: sine(10000),
    "Sine250Hz":        lambda: sine(250),
    "SineSweepNarrow":  lambda: sine_sweep(200, 2000),
    "LowFreqSweep":    lambda: sine_sweep(20, 500),
    "WhiteNoise":       lambda: white_noise(),
    "SquareWave440":    lambda: square_wave(440),
    "SquareWave100":    lambda: square_wave(100),
    "Sawtooth440":      lambda: sawtooth_wave(440),
    "Sawtooth100":      lambda: sawtooth_wave(100),
    "Triangle440":      lambda: triangle_wave(440),
    "Triangle100":      lambda: triangle_wave(100),
    "AM_1kHz":          lambda: am_modulated(1000, 5),
    "AM_440Hz":         lambda: am_modulated(440, 3),
    "FM_1kHz":          lambda: fm_modulated(1000, 200),
    "FM_440Hz":         lambda: fm_modulated(440, 100),
    "Harmonics100":     lambda: harmonic_series(100),
    "Harmonics440":     lambda: harmonic_series(440),
    "Chord_C":          lambda: major_chord(261.63),
    "Chord_A":          lambda: major_chord(440),
    "Formant_Ah":       lambda: formant_vowel(150, 0),
    "Formant_Eh":       lambda: formant_vowel(150, 1),
    "Formant_Ee":       lambda: formant_vowel(150, 2),
    "Formant_Oh":       lambda: formant_vowel(150, 3),
    "Formant_Oo":       lambda: formant_vowel(150, 4),
    "Drum120BPM":       lambda: drum_pattern(120),
    "Drum80BPM":        lambda: drum_pattern(80),
    "Bass100":          lambda: bass_line(100),
    "Bass60":           lambda: bass_line(60),
    "Pad440":           lambda: pad_texture(440),
    "Pad220":           lambda: pad_texture(220),
    "MultiToneClose":   lambda: multi_tone([440, 460, 480, 500, 520]),
}


def main():
    os.makedirs(OUT_DIR, exist_ok=True)

    total = len(TEST_SIGNALS)
    print(f"Generating {total} test files at {SR} Hz → {OUT_DIR}\n")

    for i, (name, gen_fn) in enumerate(TEST_SIGNALS.items(), 1):
        filename = f"{name}_original.wav"
        filepath = os.path.join(OUT_DIR, filename)

        print(f"[{i}/{total}] {filename}", end=" ... ", flush=True)
        data = gen_fn()
        write_wav_f32(filepath, data, SR)
        peak = np.max(np.abs(data))
        print(f"OK ({data.shape[0] / SR:.1f}s, peak={peak:.3f}, {os.path.getsize(filepath)} bytes)")

    print(f"\nDone. {total} files at {SR} Hz with _original.wav naming.")


if __name__ == "__main__":
    main()
