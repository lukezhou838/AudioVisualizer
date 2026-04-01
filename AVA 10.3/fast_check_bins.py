import math

sampleRate = 48000.0
fftSize = 2048.0
minFreq = 20.0
maxFreq = 20000.0
maxEncodeHue = 1.0 - 1.0 / 1024.0

safeMinFreq = max(0.01, minFreq)
safeMaxFreq = max(safeMinFreq + 1.0, maxFreq)

logMin = math.log10(safeMinFreq)
logMax = math.log10(safeMaxFreq)
logRange = logMax - logMin

mismatches = 0
for original_bin in range(0, int(fftSize/2 + 1)):
    freq = original_bin * sampleRate / fftSize
    
    # freqToHue
    f_clamp = max(safeMinFreq, min(safeMaxFreq, freq))
    normalizedHue = (math.log10(f_clamp) - logMin) / logRange
    hue = max(0.0, min(maxEncodeHue, normalizedHue * maxEncodeHue))
    
    # hsvToRgb -> rgbToHsv is mathematically perfect 
    
    # decodeScatterKernel
    hv = min(hue / maxEncodeHue, 1.0)
    decoded_freq = 10 ** (logMin + hv * logRange)
    
    decoded_bin = round(decoded_freq * fftSize / sampleRate)
    decoded_bin = max(0, min(1024, decoded_bin))
    
    if decoded_bin != original_bin:
        #print(f"Mismatch: Orig Bin {original_bin} -> freq {freq:.2f} -> hue {hue:.4f} -> dec_freq {decoded_freq:.2f} -> Dec Bin {decoded_bin}")
        mismatches += 1

print(f"Total mismatches: {mismatches}")
