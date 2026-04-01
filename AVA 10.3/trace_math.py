
import math

minDb = -120.0
maxDb = 0.0
amp = 10**(-6.02/20)

# Encoder
db_enc = 20 * math.log10(amp)
S = (db_enc - minDb) / (maxDb - minDb)

phase = 0.5 # radians
norm_phase = (phase + math.pi) / (2 * math.pi)
V = 1e-6 + norm_phase * (1 - 1e-6)

# decoder scatter
delta = 0.0 # meaningless for trace, just sv recovery
sv = S 

# decoder synthesis
sat = sv
db_dec = minDb + sat * (maxDb - minDb)
amp_dec = 2 ** (db_dec * 0.1660964) # which is equivalent to 10**(db_dec/20)
amp_dec_actual = 10 ** (db_dec / 20)

norm_v = (V - 1e-6) / (1 - 1e-6)
phase_dec = norm_v * 2 * math.pi - math.pi

print(f"Original Amp: {amp}, DB: {db_enc}")
print(f"Encoded S: {S}, V (Phase): {V}")
print(f"Decoded DB: {db_dec}, Amp (using exp2f): {amp_dec}, Amp (using 10^): {amp_dec_actual}")
print(f"Original Phase: {phase}, Decoded Phase: {phase_dec}")

