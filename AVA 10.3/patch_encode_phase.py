import sys
import re

def patch():
    filepath = "src/HSVEncoder.cpp"
    with open(filepath, 'r', encoding='utf-8') as f:
        content = f.read()

    pattern = re.compile(r'// Magnitude-weighted phase preserves phase coherence when.*?phase = 0\.0f;\s+}', re.DOTALL)
    
    new_phase = """// Magnitude-weighted phase using vector addition correctly preserves phase coherence
          // across the -pi to pi wrap-around boundary, resolving 180-degree flip distortions on stereo audio.
          float phase;
          if (totalMag > 1e-10f) {
              float sin_sum = std::sin(leftBin.phase) * leftMag + std::sin(rightBin.phase) * rightMag;
              float cos_sum = std::cos(leftBin.phase) * leftMag + std::cos(rightBin.phase) * rightMag;
              phase = std::atan2(sin_sum, cos_sum);
          } else {
              phase = 0.0f;
          }"""

    if pattern.search(content):
        content = pattern.sub(new_phase, content)
        with open(filepath, 'w', encoding='utf-8') as f:
            f.write(content)
        print("Patched encode phase averaging correctly.")
    else:
        print("Error: snippet not found.")
        
patch()
