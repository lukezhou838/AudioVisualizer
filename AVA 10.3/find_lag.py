import numpy as np
from scipy.io import wavfile
from scipy.signal import correlate

sr1, d1 = wavfile.read("build/Release/test_output/1kHzReference_original.wav")
sr2, d2 = wavfile.read("build/Release/test_output/1kHzReference_fftifft_v8.wav")

# Use single channel to find offset
y1 = d1[:sr1*2, 0]
y2 = d2[:sr1*2+20000, 0]

corr = correlate(y2, y1, mode="valid")
lag = np.argmax(np.abs(corr))
print(f"Detected lag for v8: {lag} samples")
