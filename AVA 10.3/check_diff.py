import numpy as np
from scipy.io import wavfile

sr, d1 = wavfile.read("build/Release/test_output/WhiteNoise_original.wav")
sr, d2 = wavfile.read("build/Release/test_output/WhiteNoise_fftifft_v8.wav")

d2 = d2[12288:]
n = min(len(d1), len(d2))

y1 = d1[10000:10010, 0]
y2 = d2[10000:10010, 0]

print("y1:\n", y1)
print("y2 (raw):\n", y2)
print("Diff:\n", y1 - y2)
