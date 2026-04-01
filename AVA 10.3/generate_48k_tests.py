"""
Generate the same 43 audio roundtrip test signals that AVA 10.3's TestRunner produces,
but at 48 kHz instead of 44.1 kHz.  Each file is 60 seconds, stereo interleaved, PCM-24.
File naming: test_input_<index>.wav  (index 01..43)
"""
import os, sys, time, math
import numpy as np
import soundfile as sf

SR = 48000
DUR = 60.0
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       "build", "Release", "test_output")

# ---------- signal generators (stereo interleaved) ----------

def stereo(mono):
    """Mono → stereo interleaved numpy array."""
    return np.column_stack((mono, mono)).astype(np.float32)

def sine(dur, freq, amp):
    t = np.arange(int(dur * SR)) / SR
    return stereo(amp * np.sin(2 * np.pi * freq * t).astype(np.float32))

def sine_sweep(dur, f0, f1, amp):
    n = int(dur * SR)
    t = np.arange(n) / SR
    phase = 2 * np.pi * f0 * dur / np.log(f1/f0) * (np.exp(t/dur * np.log(f1/f0)) - 1)
    return stereo((amp * np.sin(phase)).astype(np.float32))

def impulse(dur, amp):
    n = int(dur * SR)
    mono = np.zeros(n, dtype=np.float32)
    mono[int(0.5 * SR)] = amp  # impulse at 0.5s
    return stereo(mono)

def click_track(dur, amp, clicks_per_sec):
    n = int(dur * SR)
    mono = np.zeros(n, dtype=np.float32)
    period = int(SR / clicks_per_sec)
    for i in range(0, n, period):
        end = min(i + 48, n)  # ~1ms click
        mono[i:end] = amp * (1 - np.arange(end - i) / 48.0).astype(np.float32)
    return stereo(mono)

def pink_noise(dur, amp):
    """Voss-McCartney pink noise."""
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

def white_noise(dur, amp):
    rng = np.random.default_rng(123)
    mono = (amp * rng.uniform(-1, 1, int(dur * SR))).astype(np.float32)
    return stereo(mono)

def multi_tone(dur, freqs, amp):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for f in freqs:
        mono += np.sin(2 * np.pi * f * t)
    mono *= amp / len(freqs)
    return stereo(mono.astype(np.float32))

def stereo_test(dur, amp):
    t = np.arange(int(dur * SR)) / SR
    left  = (amp * np.sin(2 * np.pi * 440 * t)).astype(np.float32)
    right = (amp * np.sin(2 * np.pi * 880 * t)).astype(np.float32)
    return np.column_stack((left, right)).astype(np.float32)

def dynamic_range(dur, freq, amp):
    n = int(dur * SR)
    t = np.arange(n) / SR
    fade_in = np.clip(t / 2.0, 0, 1)
    fade_out = np.clip((dur - t) / 2.0, 0, 1)
    env = fade_in * fade_out
    mono = (amp * env * np.sin(2 * np.pi * freq * t)).astype(np.float32)
    return stereo(mono)

def square_wave(dur, freq, amp):
    t = np.arange(int(dur * SR)) / SR
    # Band-limited: sum odd harmonics up to Nyquist
    mono = np.zeros(len(t), dtype=np.float64)
    for k in range(1, 100, 2):
        if k * freq > SR / 2:
            break
        mono += np.sin(2 * np.pi * k * freq * t) / k
    mono *= amp * 4 / np.pi
    return stereo(mono.astype(np.float32))

def sawtooth_wave(dur, freq, amp):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for k in range(1, 200):
        if k * freq > SR / 2:
            break
        sign = (-1)**(k+1)
        mono += sign * np.sin(2 * np.pi * k * freq * t) / k
    mono *= amp * 2 / np.pi
    return stereo(mono.astype(np.float32))

def triangle_wave(dur, freq, amp):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for k in range(0, 50):
        n = 2 * k + 1
        if n * freq > SR / 2:
            break
        mono += ((-1)**k) * np.sin(2 * np.pi * n * freq * t) / (n * n)
    mono *= amp * 8 / (np.pi * np.pi)
    return stereo(mono.astype(np.float32))

def am_modulated(dur, carrier, mod_freq, amp):
    t = np.arange(int(dur * SR)) / SR
    envelope = 1.0 + 0.8 * np.sin(2 * np.pi * mod_freq * t)
    mono = (amp * envelope * np.sin(2 * np.pi * carrier * t)).astype(np.float32)
    return stereo(mono)

def fm_modulated(dur, carrier, mod_freq, amp):
    t = np.arange(int(dur * SR)) / SR
    mod_index = 3.0
    phase = 2 * np.pi * carrier * t + mod_index * np.sin(2 * np.pi * mod_freq * t)
    mono = (amp * np.sin(phase)).astype(np.float32)
    return stereo(mono)

def harmonic_series(dur, fundamental, amp):
    t = np.arange(int(dur * SR)) / SR
    mono = np.zeros(len(t), dtype=np.float64)
    for k in range(1, 21):
        if k * fundamental > SR / 2:
            break
        gain = 10 ** (-3.0 * (k - 1) / 20.0)  # -3 dB per harmonic
        mono += gain * np.sin(2 * np.pi * k * fundamental * t)
    mx = np.max(np.abs(mono))
    if mx > 0:
        mono *= amp / mx
    return stereo(mono.astype(np.float32))

def major_chord(dur, root, amp):
    # Root + major third + perfect fifth
    freqs = [root, root * 5/4, root * 3/2]
    return multi_tone(dur, freqs, amp)

def formant_vowel(dur, f0, vowel_idx, amp):
    """Simple formant synthesis using sinusoids at formant frequencies."""
    vowel_formants = [
        [800, 1150, 2900],    # 'ah'
        [400, 1600, 2700],    # 'eh'
        [350, 2300, 3000],    # 'ee'
        [450, 800, 2830],     # 'oh'
        [325, 700, 2530],     # 'oo'
    ]
    formants = vowel_formants[int(vowel_idx) % 5]
    t = np.arange(int(dur * SR)) / SR
    # Glottal pulse train
    pulse = np.zeros(len(t), dtype=np.float64)
    for k in range(1, 40):
        if k * f0 > SR / 2:
            break
        pulse += np.sin(2 * np.pi * k * f0 * t) / k
    # Apply formant resonances (simplified as amplitude weighting)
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

def drum_pattern(dur, bpm, amp):
    n = int(dur * SR)
    mono = np.zeros(n, dtype=np.float32)
    beat_samples = int(60.0 / bpm * SR)
    rng = np.random.default_rng(77)
    for beat in range(int(dur * bpm / 60)):
        pos = beat * beat_samples
        if pos >= n:
            break
        # Kick on beats 0,2 ; snare on 1,3
        if beat % 4 in (0, 2):
            # Kick: 60Hz sine with fast decay
            kick_len = min(int(0.15 * SR), n - pos)
            t = np.arange(kick_len) / SR
            env = np.exp(-t * 20)
            mono[pos:pos+kick_len] += (amp * env * np.sin(2*np.pi*60*t)).astype(np.float32)
        if beat % 4 in (1, 3):
            # Snare: noise burst
            snare_len = min(int(0.08 * SR), n - pos)
            t = np.arange(snare_len) / SR
            env = np.exp(-t * 30)
            mono[pos:pos+snare_len] += (amp * 0.6 * env * rng.uniform(-1,1,snare_len)).astype(np.float32)
        # Hi-hat on every 8th
        if beat % 2 == 0:
            hh_len = min(int(0.02 * SR), n - pos)
            t = np.arange(hh_len) / SR
            env = np.exp(-t * 80)
            mono[pos:pos+hh_len] += (amp * 0.3 * env * rng.uniform(-1,1,hh_len)).astype(np.float32)
    return stereo(mono)

def bass_line(dur, base_freq, amp):
    n = int(dur * SR)
    t_full = np.arange(n) / SR
    # Simple repeating bass pattern: root, root, fifth, fourth
    pattern = [1.0, 1.0, 1.5, 4/3]
    note_dur = 0.5  # seconds per note
    mono = np.zeros(n, dtype=np.float32)
    for i in range(int(dur / note_dur)):
        start = int(i * note_dur * SR)
        end = min(start + int(note_dur * SR), n)
        freq = base_freq * pattern[i % len(pattern)]
        t = np.arange(end - start) / SR
        env = np.exp(-t * 2)
        mono[start:end] += (amp * env * np.sin(2*np.pi*freq*t)).astype(np.float32)
    return stereo(mono)

def pad_texture(dur, base_freq, amp):
    n = int(dur * SR)
    t = np.arange(n) / SR
    # Several detuned sine waves
    mono = np.zeros(n, dtype=np.float64)
    detune = [0.98, 0.99, 1.0, 1.01, 1.02]
    for d in detune:
        mono += np.sin(2 * np.pi * base_freq * d * t)
        mono += 0.5 * np.sin(2 * np.pi * base_freq * 2 * d * t)
    mx = np.max(np.abs(mono))
    if mx > 0:
        mono *= amp / mx
    return stereo(mono.astype(np.float32))

# ---------- test case definitions (matching TestRunner.h) ----------

TEST_CASES = [
    # 1-9: Basic reference & existing types
    ("01_1kHzReference",     lambda: sine(DUR, 1000, 0.707)),
    ("02_SineSweep",         lambda: sine_sweep(DUR, 20, 20000, 0.8)),
    ("03_ImpulseResponse",   lambda: impulse(DUR, 0.9)),
    ("04_ClickTrack",        lambda: click_track(DUR, 0.8, 4)),
    ("05_PinkNoise",         lambda: pink_noise(DUR, 0.7)),
    ("06_MultiTone",         lambda: multi_tone(DUR, [100,440,1000,5000,10000], 0.5)),
    ("07_StereoImaging",     lambda: stereo_test(DUR, 0.7)),
    ("08_DynamicRange",      lambda: dynamic_range(DUR, 1000, 0.8)),
    ("09_HSVRoundtrip",      lambda: sine_sweep(DUR, 100, 10000, 0.7)),
    # 10-14: Single tones
    ("10_Sine100Hz",         lambda: sine(DUR, 100, 0.8)),
    ("11_Sine440Hz",         lambda: sine(DUR, 440, 0.8)),
    ("12_Sine5kHz",          lambda: sine(DUR, 5000, 0.8)),
    ("13_Sine10kHz",         lambda: sine(DUR, 10000, 0.8)),
    ("14_Sine250Hz",         lambda: sine(DUR, 250, 0.8)),
    # 15-16: Sweeps
    ("15_SweepNarrow",       lambda: sine_sweep(DUR, 200, 2000, 0.8)),
    ("16_LowFreqSweep",     lambda: sine_sweep(DUR, 20, 500, 0.8)),
    # 17: White noise
    ("17_WhiteNoise",        lambda: white_noise(DUR, 0.5)),
    # 18-19: Square waves
    ("18_SquareWave440",     lambda: square_wave(DUR, 440, 0.7)),
    ("19_SquareWave100",     lambda: square_wave(DUR, 100, 0.7)),
    # 20-23: Sawtooth & triangle
    ("20_Sawtooth440",       lambda: sawtooth_wave(DUR, 440, 0.7)),
    ("21_Sawtooth100",       lambda: sawtooth_wave(DUR, 100, 0.7)),
    ("22_Triangle440",       lambda: triangle_wave(DUR, 440, 0.7)),
    ("23_Triangle100",       lambda: triangle_wave(DUR, 100, 0.7)),
    # 24-25: AM
    ("24_AM_1kHz",           lambda: am_modulated(DUR, 1000, 5, 0.8)),
    ("25_AM_440Hz",          lambda: am_modulated(DUR, 440, 3, 0.8)),
    # 26-27: FM
    ("26_FM_1kHz",           lambda: fm_modulated(DUR, 1000, 200, 0.8)),
    ("27_FM_440Hz",          lambda: fm_modulated(DUR, 440, 100, 0.8)),
    # 28-29: Harmonic series
    ("28_Harmonics100",      lambda: harmonic_series(DUR, 100, 0.7)),
    ("29_Harmonics440",      lambda: harmonic_series(DUR, 440, 0.7)),
    # 30-31: Major chords
    ("30_Chord_C",           lambda: major_chord(DUR, 261.63, 0.7)),
    ("31_Chord_A",           lambda: major_chord(DUR, 440, 0.7)),
    # 32-36: Formant vowels
    ("32_Formant_Ah",        lambda: formant_vowel(DUR, 150, 0, 0.7)),
    ("33_Formant_Eh",        lambda: formant_vowel(DUR, 150, 1, 0.7)),
    ("34_Formant_Ee",        lambda: formant_vowel(DUR, 150, 2, 0.7)),
    ("35_Formant_Oh",        lambda: formant_vowel(DUR, 150, 3, 0.7)),
    ("36_Formant_Oo",        lambda: formant_vowel(DUR, 150, 4, 0.7)),
    # 37-38: Drum patterns
    ("37_Drum120BPM",        lambda: drum_pattern(DUR, 120, 0.8)),
    ("38_Drum80BPM",         lambda: drum_pattern(DUR, 80, 0.8)),
    # 39-40: Bass lines
    ("39_Bass100",           lambda: bass_line(DUR, 100, 0.8)),
    ("40_Bass60",            lambda: bass_line(DUR, 60, 0.8)),
    # 41-42: Pad textures
    ("41_Pad440",            lambda: pad_texture(DUR, 440, 0.6)),
    ("42_Pad220",            lambda: pad_texture(DUR, 220, 0.6)),
    # 43: Multi-tone close spacing
    ("43_MultiToneClose",    lambda: multi_tone(DUR, [440,460,480,500,520], 0.5)),
]

# Tests 44-50 are visual source tests (no audio input files)
# Tests 51-59 are stability tests (generated differently)
# We also generate the stability tests that produce audio:
STABILITY_TESTS = [
    ("51_Silence",           lambda: stereo(np.zeros(int(DUR*SR), dtype=np.float32))),
    ("52_AmpStab_1kHz",      lambda: sine(DUR, 1000, 0.5)),
    ("53_AmpStab_100Hz",     lambda: sine(DUR, 100, 0.5)),
    ("54_AmpStab_5kHz",      lambda: sine(DUR, 5000, 0.5)),
    ("55_FreqStab_440Hz",    lambda: sine(DUR, 440, 0.5)),
    ("56_FreqStab_1kHz",     lambda: sine(DUR, 1000, 0.5)),
    ("57_ConstAmpSweep",     lambda: sine_sweep(DUR, 100, 10000, 0.5)),
    ("58_PhaseAccum",        lambda: sine(DUR, 1000, 0.707)),
    ("59_AmpNorm",           lambda: multi_tone(DUR, [200,500,1000,2000,5000], 0.5)),
]

def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    
    all_tests = TEST_CASES + STABILITY_TESTS
    print(f"Generating {len(all_tests)} test files at {SR} Hz in:\n  {OUT_DIR}\n")
    
    for i, (name, gen_fn) in enumerate(all_tests):
        ts = int(time.time() * 10_000_000) + i  # unique timestamp
        filename = f"test_input_{ts}.wav"
        filepath = os.path.join(OUT_DIR, filename)
        
        print(f"[{i+1}/{len(all_tests)}] {name} → {filename}", end=" ", flush=True)
        data = gen_fn()
        sf.write(filepath, data, SR, subtype="PCM_24")
        print(f"OK ({data.shape[0]/SR:.1f}s, peak={np.max(np.abs(data)):.3f})")
    
    print(f"\nDone. {len(all_tests)} files generated at {SR} Hz.")

if __name__ == "__main__":
    main()
