import numpy as np
import scipy.fft as fft

N = 4096
hop = 1024
fs = 48000
t = np.arange(N*4)
x = 0.707 * np.cos(2*np.pi*1000*t/fs)

n = np.arange(N)
w = 0.5 * (1 - np.cos(2*np.pi*n/(N-1)))
sw = w / 1.5

out = np.zeros(N*4)
for i in range(12):
    xr = x[i*hop : i*hop + N]
    if len(xr) < N: break
    
    # Analyze
    xw = xr * w
    
    # FFT
    X = fft.rfft(xw)
    
    # Mag/Phase exactly like getFrame/setProcessedFrame
    nf = np.full(len(X), 2.0/N)
    nf[0] = 1.0/N
    nf[-1] = 1.0/N
    
    mag = np.abs(X) * nf
    phase = np.angle(X)
    
    mag_restored = mag / nf
    X_restored = mag_restored * np.exp(1j * phase)
    
    # IFFT
    xr_restored = fft.irfft(X_restored, n=N) * N
    
    # Synthesis & WOLA
    out[i*hop : i*hop + N] += xr_restored * sw / N

print(f"Peak out: {np.max(out[4096:5120])}")
