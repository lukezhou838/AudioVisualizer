import re

with open('src/Application.cpp', 'r', encoding='utf-8') as f:
    code = f.read()

# I want to inject a debug print for the exactly observed gain in audioCallback
patch = '''        for (int i = 0; i < numFrames * 2; ++i) {
            float sample;
            if (!m_outputRing.pop(sample)) {
                output[i] = 0.0f;
                hadUnderrun = true;
                underrunCount++;
            } else {
                float out = sample * outGain;
                m_lastOutputSample[i & 1] = out;
                output[i] = out;
                
                // My hacky debug
                static float max_in = 0.0f, max_out = 0.0f;
                // input buffer may have interleaved data
                float in_val = m_signalPassthrough ? input[i] : (m_testAudioPlayer ? m_testAudioPlayer->m_lastPlayed[i&1] : input[i]);
                if (abs(in_val) > max_in) max_in = abs(in_val);
                if (abs(out) > max_out) max_out = abs(out);
                static int dbg_count = 0;
                if (++dbg_count % 96000 == 0) {
                    std::cout << "[DEBUG_AUDIO] peak in=" << max_in << ", peak out=" << max_out << std::endl;
                    max_in = 0; max_out = 0;
                }
            }
        }
'''

code = re.sub(r'        for \(int i = 0; i < numFrames \* 2; \+\+i\) \{\n            float sample;\n            if \(!m_outputRing\.pop\(sample\)\) \{\n                output\[i\] = 0\.0f;\n                hadUnderrun = true;\n                underrunCount\+\+;\n            \} else \{\n                float out = sample \* outGain;\n                m_lastOutputSample\[i & 1\] = out;\n                output\[i\] = out;\n            \}\n        \}', patch, code, flags=re.MULTILINE|re.DOTALL)

with open('src/Application.cpp', 'w', encoding='utf-8') as f:
    f.write(code)
