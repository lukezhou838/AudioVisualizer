import re

def inplace_replace(filepath, mapping):
    with open(filepath, 'r', encoding='utf-8') as f:
        content = f.read()
    
    for old, new in mapping.items():
        if old not in content:
            print(f"WARNING: String not found in {filepath}:\n{old}")
        else:
            content = content.replace(old, new)
            print(f"Replaced in {filepath}")
            
    with open(filepath, 'w', encoding='utf-8') as f:
        f.write(content)

# HSVEncoder.cpp
hsv_old_1 = """float HSVEncoder::phaseToValue(float phase) {
    // Map phase from [-π, π] to [0, 1]
    return std::clamp((phase + static_cast<float>(M_PI)) / (2.0f * static_cast<float>(M_PI)), 0.0f, 1.0f);
}"""

hsv_new_1 = """float HSVEncoder::phaseToValue(float phase) {
    // Map phase from [-π, π] to [0.01, 1.0] to prevent the V=0 singularity which destroys Hue and Saturation
    float normalized = std::clamp((phase + static_cast<float>(M_PI)) / (2.0f * static_cast<float>(M_PI)), 0.0f, 1.0f);
    return 0.01f + normalized * 0.99f;
}"""

hsv_old_2 = """float HSVEncoder::valueToPhase(float value) {
    // Map value from [0, 1] to [-π, π]
    return std::clamp(value, 0.0f, 1.0f) * 2.0f * static_cast<float>(M_PI) - static_cast<float>(M_PI);
}"""

hsv_new_2 = """float HSVEncoder::valueToPhase(float value) {
    // Map value from [0.01, 1.0] to [-π, π]
    float normalized = std::clamp((value - 0.01f) / 0.99f, 0.0f, 1.0f);
    return normalized * 2.0f * static_cast<float>(M_PI) - static_cast<float>(M_PI);
}"""

inplace_replace("src/HSVEncoder.cpp", {
    hsv_old_1: hsv_new_1,
    hsv_old_2: hsv_new_2
})

# SpectralProcessor.cu
cu_old_1 = """        float avgValue = acc.valueSum / ((acc.satSum > 1e-7f) ? acc.satSum : (float)acc.pixelCount);
        phase = avgValue * 6.28318530717958647692f - 3.14159265358979323846f;
        phaseAccum[bin] = phase;"""

cu_new_1 = """        float avgValue = acc.valueSum / ((acc.satSum > 1e-7f) ? acc.satSum : (float)acc.pixelCount);
        // Map value from [0.01, 1.0] back to [-π, π] (matching HSVEncoder::valueToPhase)
        float normalized = fmaxf(0.0f, fminf(1.0f, (avgValue - 0.01f) / 0.99f));
        phase = normalized * 6.28318530717958647692f - 3.14159265358979323846f;
        phaseAccum[bin] = phase;"""

inplace_replace("src/SpectralProcessor.cu", {
    cu_old_1: cu_new_1
})

print("Done patching.")
