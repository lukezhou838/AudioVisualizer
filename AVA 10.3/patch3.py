import sys

def patch():
    filepath = "src/SpectralProcessor.cu"
    with open(filepath, 'r', encoding='utf-8') as f:
        content = f.read()

    old_ola = """    // OLA correction: synthesisWindow divides by colaFactor (\u03a3w\xb2 = 1.5 for Hann@75%),
    // but additive synthesis output is unwindowed, so OLA sees \u03a3w = 2.0 instead.
    // Correction = \u03a3w\xb2/\u03a3w = 1.5/2.0 = 0.75 compensates the gain mismatch.      
    float fftSizeF = (float)fftSize * olaCorrectionFactor;"""

    new_ola = """    // OLA correction: synthesisWindow divides by colaFactor (\u03a3w\xb2 = 1.5 for Hann@75%).
    // For pure TD visuals (isExternalSource=1), additive synthesis is unwindowed, so OLA sees \u03a3w = 2.0 instead, needing the 0.75 correction.
    // For roundtrip audio (isExternalSource=0), the bins perfectly reconstruct the Hann-windowed block, so NO correction is needed.
    float effectiveOlaFactor = isExternalSource ? olaCorrectionFactor : 1.0f;
    float fftSizeF = (float)fftSize * effectiveOlaFactor;"""

    if old_ola in content:
        content = content.replace(old_ola, new_ola)
        with open(filepath, 'w', encoding='utf-8') as f:
            f.write(content)
        print("Patched OLA Factor correctly.")
    else:
        print("Error: OLA snippet not found.")
        print(repr(content[content.find("OLA correction"):content.find("float fftSizeF") + 50]))

patch()
