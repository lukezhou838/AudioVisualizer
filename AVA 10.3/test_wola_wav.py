import numpy as np
from scipy.io import wavfile

# Load 1kHz wave test file
sr, data = wavfile.read('build/Release/test_output/1kHzReference_original.wav')
# Normalize float if it is int
if data.dtype == np.int16:
    data = data.astype(np.float32) / 32768.0
elif data.dtype == np.int32:
    data = data.astype(np.float32) / 2147483648.0

orig_peak = np.max(np.abs(data))
print(f'Original peak: {orig_peak}')

# C++ WOLA
size = 4096
hop = 1024
overlap_count = size // hop

idx = np.arange(size)
window = 0.5 * (1.0 - np.cos(2.0 * np.pi * idx / (size - 1)))
cola_factor = (size / hop) * 0.375
synthesis_window = window / cola_factor

num_bins = size // 2 + 1
output_buffer = np.zeros(len(data) + size * 4)

for i in range(0, len(data) - size, hop):
    # chunk
    chunk = data[i:i+size, 0] if len(data.shape) > 1 else data[i:i+size]
    chunk = chunk * window
    
    spectrum = np.fft.rfft(chunk)

    magnitudes = np.abs(spectrum)
    phases = np.angle(spectrum)

    for j in range(num_bins):
        nf = 1.0 / size if (j == 0 or j == num_bins - 1) else (2.0 / size)
        magnitudes[j] *= nf
        # and back
        magnitudes[j] /= nf
        
    new_spectrum = magnitudes * np.exp(1j * phases)
    
    ifft_out = np.fft.irfft(new_spectrum) * size
    
    output_buffer[i:i+size] += ifft_out * (1.0 / size) * synthesis_window

out_peak = np.max(np.abs(output_buffer[size*2:len(data)-size*2]))
print(f'Output peak: {out_peak}')
print(f'Ratio: {out_peak / orig_peak}')

