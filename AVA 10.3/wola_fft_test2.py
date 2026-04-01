import numpy as np

# C++ parameters
size = 4096
hop = 1024
overlap_count = size // hop

# 1. create input signal
# e.g a constant DC value 1.0, wait no a cosine
t = np.arange(size * 10)
signal = np.cos(2 * np.pi * 1000 * t / 48000)

# C++ Window Generation
idx = np.arange(size)
window = 0.5 * (1.0 - np.cos(2.0 * np.pi * idx / (size - 1)))
cola_factor = (size / hop) * 0.375
synthesis_window = window / cola_factor

print(f'Cola Factor: {cola_factor}')

# buffers
output_buffer = np.zeros(size * 10)

# process
num_bins = size // 2 + 1
for i in range(0, len(signal) - size, hop):
    # 1. extract chunk and apply analysis window
    chunk = signal[i:i+size] * window
    
    # 2. R2C FFT (analogous to cufftExecR2C)
    spectrum = np.fft.rfft(chunk)  # wait, numpy normalizes by what? None. So numpy FFT == cuFFT R2C. 
    
    # Let's check magnitude extraction
    magnitudes = np.zeros(num_bins)
    phases = np.zeros(num_bins)
    
    magnitudes = np.abs(spectrum)
    phases = np.angle(spectrum)
    
    # scale magnitudes inside getFrame:
    # float nf = (j == 0 || j == numBins - 1) ? (1.0f / N) : (2.0f / N)
    # magnitude *= nf
    for j in range(num_bins):
        nf = 1.0 / size if (j == 0 or j == num_bins - 1) else (2.0 / size)
        magnitudes[j] *= nf
        
    # setProcessedFrame
    # float nf = (j == 0 || j == numBins - 1) ? (1.0f / N) : (2.0f / N)
    # mag /= nf
    for j in range(num_bins):
        nf = 1.0 / size if (j == 0 or j == num_bins - 1) else (2.0 / size)
        magnitudes[j] /= nf
        
    # Reconstruct spectrum
    new_spectrum = magnitudes * np.exp(1j * phases)
    
    # 3. IFFT (analogous to cufftExecC2R)
    # wait! numpy irfft normalizes by 1/N. cuFFT does NOT.
    # To mimic cuFFT:
    ifft_out = np.fft.irfft(new_spectrum) * size
    
    # 4. WOLA accumulation
    inv_norm = 1.0 / size
    # m_outputLeftBuffer[outIdx]  += outputLeft[i]  * invNorm * m_synthesisWindow[i];
    output_buffer[i:i+size] += ifft_out * inv_norm * synthesis_window

max_val = np.max(output_buffer[size*2:size*8])
print(f'Max original: {np.max(signal)}')
print(f'Max WOLA output: {max_val}')

