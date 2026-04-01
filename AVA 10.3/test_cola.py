import numpy as np

N = 4096
H = 1024
beta = 8.0

def kaiser(n, N, beta):
    # exact formula
    r = 2.0 * n / (N - 1) - 1.0
    arg = beta * np.sqrt(max(0, 1.0 - r**2))
    # approximate I0
    num = np.i0(arg)
    den = np.i0(beta)
    return num / den

w = np.array([kaiser(i, N, beta) for i in range(N)])

# The current AVA logic:
energy_sum = np.sum(w * w)
cola_factor = energy_sum / H
w_syn = w / cola_factor

# OLA sum:
S = np.zeros(N)
for h in range(-N, N, H):
    for n in range(N):
        idx = n - h
        if 0 <= idx < N:
            S[n] += w[idx] * w_syn[idx]

print(f"Old OLA S range: {np.min(S):.6f} to {np.max(S):.6f}")

# Perfect synthesis window:
# We know that for a perfectly reconstructed signal, sum_m w(n - mH) w_syn(n - mH) = 1.0
# To preserve the window shape, we make w_syn(n) = w(n) / sum_m w(n - mH)^2
W_sq_sum = np.zeros(N)
for n in range(N):
    for m in range(-10, 10):
        idx = n - m * H
        if 0 <= idx < N:
            W_sq_sum[n] += w[idx]**2

perfect_syn = w / W_sq_sum

S_new = np.zeros(N)
for h in range(-N, N, H):
    for n in range(N):
        idx = n - h
        if 0 <= idx < N:
            S_new[n] += w[idx] * perfect_syn[idx]

print(f"New OLA S range: {np.min(S_new):.6f} to {np.max(S_new):.6f}")

