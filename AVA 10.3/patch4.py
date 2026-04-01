import sys

with open("src/SpectralProcessor.cu", "r", encoding="utf-8") as f:
    text = f.read()

# Replace OLA branch
old_ola = """    // Pan (0 = left, 1 = right)
    float pan = (acc.satSum > 0.0f) ? (acc.panSum / acc.satSum) : 0.5f;
    pan = fmaxf(0.0f, fminf(1.0f, pan));

    // OLA correction: synthesisWindow divides by colaFactor (Σw² = 1.5 for Hann@75%).
    // For pure TD visuals (isExternalSource=1), additive synthesis is unwindowed, so OLA sees Σw = 2.0 instead, needing the 0.75 correction.
    // For roundtrip audio (isExternalSource=0), the bins perfectly reconstruct the Hann-windowed block, so NO correction is needed.
    float effectiveOlaFactor = isExternalSource ? olaCorrectionFactor : 1.0f;   
    float fftSizeF = (float)fftSize * effectiveOlaFactor;"""

new_ola = """    // Pan (0 = left, 1 = right)
    float pan = (acc.satSum > 0.0f) ? (acc.panSum / acc.satSum) : 0.5f;
    pan = fmaxf(0.0f, fminf(1.0f, pan));

    // OLA correction: synthesisWindow divides by colaFactor (Σw² = 1.5 for Hann@75%).
    float effectiveOlaFactor = olaCorrectionFactor;   
    float fftSizeF = (float)fftSize * effectiveOlaFactor;"""

text = text.replace(old_ola, new_ola)


# Replace Freq branch
old_freq = """    // --- Normal bins: sinusoidal reconstruction ---
    float freq;
    if (isExternalSource) {
        freq = (acc.satSum > 0.0f) ? (acc.freqSum / acc.satSum) : 0.0f;
        if (freq <= 0.0f) return;
    } else {
        freq = (float)bin * sampleRate / (float)fftSize;
        if (freq <= 0.0f) return;
    }"""

new_freq = """    // --- Normal bins: sinusoidal reconstruction ---
    float freq = (acc.satSum > 0.0f) ? (acc.freqSum / acc.satSum) : 0.0f;
    if (freq <= 0.0f) return;"""

text = text.replace(old_freq, new_freq)

# Replace 0.01 floor with 1e-6f
old_floor = """        // Map value from [0.01, 1.0] back to [-π, π] (matching HSVEncoder::valueToPhase)
        float normalized = fmaxf(0.0f, fminf(1.0f, (avgValue - 0.01f) / 0.99f));"""

new_floor = """        // Map value from [1e-6, 1.0] back to [-π, π] (matching HSVEncoder::valueToPhase)
        float normalized = fmaxf(0.0f, fminf(1.0f, (avgValue - 1e-6f) / (1.0f - 1e-6f)));"""

text = text.replace(old_floor, new_floor)

with open("src/SpectralProcessor.cu", "w", encoding="utf-8") as f:
    f.write(text)

print("Replaced SpectralProcessor branches!")
