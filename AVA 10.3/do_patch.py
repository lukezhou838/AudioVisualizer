
import sys
with open("src/SpectralProcessor.cu", "r", encoding="utf-8") as f:
    text = f.read()

start_sig = "__global__ void additiveSynthesisKernel("
end_sig = "} // anonymous namespace"
start_idx = text.find(start_sig)
end_idx = text.find(end_sig, start_idx)

new_kernel = """__global__ void additiveSynthesisKernel(
    const BinAccumGPU* binData,
    float* outputLeft, float* outputRight,
    int numBins, int fftSize,
    float sampleRate,
    float minDb, float maxDb,
    int isExternalSource,
    float* phaseAccum, int hopSize,
    float olaCorrectionFactor)
{
    int bin = blockIdx.x * blockDim.x + threadIdx.x;
    if (bin >= numBins) return;

    const BinAccumGPU& acc = binData[bin];
    float maxSat = __uint_as_float(acc.maxSatRaw);
    if (maxSat < 1e-7f) return;

    // saturation → dB → linear amplitude
    float db        = minDb + maxSat * (maxDb - minDb);
    float magnitude = exp2f(db * 0.16609640f);

    // Pan (0 = left, 1 = right)
    float pan = (acc.satSum > 0.0f) ? (acc.panSum / acc.satSum) : 0.5f;
    pan = fmaxf(0.0f, fminf(1.0f, pan));

    // OLA correction: synthesisWindow divides by colaFactor (Σw² = 1.5 for Hann@75%),
    // but additive synthesis output is unwindowed, so OLA sees Σw = 2.0 instead.
    // Correction = Σw²/Σw = 1.5/2.0 = 0.75 compensates the gain mismatch.      
    float fftSizeF = (float)fftSize * olaCorrectionFactor;

    // --- DC bin (bin 0): constant offset, no sinusoid ---
    if (bin == 0) {
        float leftAmp  = magnitude * (1.0f - pan) * fftSizeF;
        float rightAmp = magnitude * pan           * fftSizeF;
        for (int n = 0; n < fftSize; ++n) {
            atomicAdd(&outputLeft[n],  leftAmp);
            atomicAdd(&outputRight[n], rightAmp);
        }
        return;
    }

    // --- Nyquist bin (bin N/2): alternating ±1, cos(π·n) = (-1)^n ---
    if (bin == numBins - 1) {
        float leftAmp  = magnitude * (1.0f - pan) * fftSizeF;
        float rightAmp = magnitude * pan           * fftSizeF;
        for (int n = 0; n < fftSize; ++n) {
            float s = (n & 1) ? -1.0f : 1.0f;
            atomicAdd(&outputLeft[n],  s * leftAmp);
            atomicAdd(&outputRight[n], s * rightAmp);
        }
        return;
    }

    // --- Normal bins: sinusoidal reconstruction ---
    float freq;
    if (isExternalSource) {
        freq = (acc.satSum > 0.0f) ? (acc.freqSum / acc.satSum) : 0.0f;
        if (freq <= 0.0f) return;
    } else {
        freq = (float)bin * sampleRate / (float)fftSize;
        if (freq <= 0.0f) return;
    }

    // Visual data provided phase?
    float phase;
    if (acc.satSum > 1e-7f || acc.pixelCount > 0) {
        // We have visual data for this bin, read encoded phase from valueSum
        float avgValue = acc.valueSum / ((acc.satSum > 1e-7f) ? acc.satSum : (float)acc.pixelCount);
        phase = avgValue * 6.28318530717958647692f - 3.14159265358979323846f;
        phaseAccum[bin] = phase; 
    } else {
        phase = phaseAccum[bin];
    }

    // Advance phase accumulator for the next frame
    double phaseAdvD = 2.0 * 3.14159265358979323846 * (double)freq * (double)hopSize / (double)sampleRate;
    double nextPhaseD = (double)phase + phaseAdvD;
    nextPhaseD = nextPhaseD - 6.28318530717958647692 * floor(nextPhaseD / 6.28318530717958647692);
    phaseAccum[bin] = (float)nextPhaseD;

    // magMult=2 doubles positive-frequency bins to match C2R IFFT convention   
    float magMult  = 2.0f;
    float leftAmp  = magnitude * magMult * (1.0f - pan) * fftSizeF;
    float rightAmp = magnitude * magMult * pan           * fftSizeF;

    float phaseInc = 2.0f * 3.14159265358979f * freq / sampleRate;

    for (int n = 0; n < fftSize; ++n) {
        float samplePhase = phase + phaseInc * (float)n;
        float s = __cosf(samplePhase);
        atomicAdd(&outputLeft[n],  s * leftAmp);
        atomicAdd(&outputRight[n], s * rightAmp);
    }
}

"""

new_text = text[:start_idx] + new_kernel + text[end_idx:]

with open("src/SpectralProcessor.cu", "w", encoding="utf-8") as f:
    f.write(new_text)

print("Patch applied.")

