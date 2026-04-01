import sys
import re

with open("src/Application.cpp", "r", encoding="utf-8") as f:
    text = f.read()

text = re.sub(r'gpuParams = m_decodeParams;\s*gpuParams\.isExternalSource = false;\s*}', 
              'gpuParams = m_decodeParams;\n                }', text)

with open("src/Application.cpp", "w", encoding="utf-8") as f:
    f.write(text)

print("regex replaced")
