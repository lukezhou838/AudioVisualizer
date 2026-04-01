import os
import wave
import struct

def trim_wav(input_path, output_path, samples_to_trim):
    with wave.open(input_path, "rb") as win:
        n_channels = win.getnchannels()
        sampwidth = win.getsampwidth()
        framerate = win.getframerate()
        n_frames = win.getnframes()
        if n_frames <= samples_to_trim: return
        win.readframes(samples_to_trim)
        remaining = win.readframes(n_frames - samples_to_trim)
    with wave.open(output_path, "wb") as wout:
        wout.setnchannels(n_channels)
        wout.setsampwidth(sampwidth)
        wout.setframerate(framerate)
        wout.writeframes(remaining)

files = [
    "1kHzReference_fftifft_v8.wav",
    "WhiteNoise_fftifft_v8.wav",
    "LowFreqSweep_fftifft_v8.wav",
    "StereoImaging_fftifft_v8.wav",
    "MultiToneClose_fftifft_v8.wav",
    "BeeMoved48k_fftifft_v8.wav"
]
for f in files:
    inf = os.path.join("build", "Release", "test_output", f)
    outf = os.path.join("build", "Release", "test_output", f.replace("_v8.wav", "_v8_trimmed.wav"))
    if os.path.exists(inf):
        trim_wav(inf, outf, 12288)
        print(f"Trimmed {f} -> {outf}")
    else:
        print(f"Missing {f}")
