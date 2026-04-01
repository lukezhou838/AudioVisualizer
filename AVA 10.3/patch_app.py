import sys
import re

def patch():
    filepath = "src/Application.cpp"
    with open(filepath, 'r', encoding='utf-8') as f:
        content = f.read()

    pattern = re.compile(r'else if\s*\(\s*m_settings\.codecTest\s*\)\s*\{(.*?gpuParams\s*=\s*m_decodeParams\s*;)(.*?)\}', re.DOTALL)
    
    def repl(m):
        return 'else if (m_settings.codecTest) {' + m.group(1) + '\n                    gpuParams.isExternalSource = false;' + m.group(2) + '}'

    if pattern.search(content):
        content = pattern.sub(repl, content, count=1)
        with open(filepath, 'w', encoding='utf-8') as f:
            f.write(content)
        print("Patched Application.cpp isExternalSource flag.")
    else:
        print("Error: snippet not found.")
        
patch()
