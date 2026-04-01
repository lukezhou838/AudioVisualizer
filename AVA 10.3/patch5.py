import sys

with open("src/Application.cpp", "r", encoding="utf-8") as f:
    text = f.read()

old_codecTest = """            else if (m_settings.codecTest) {
                // codecTest: Encode HSV -> Decode HSV native loopback (no Spout/TD).
                // m_sendFrame was already populated by HSVEncoder::encode above.
                // Now we immediately decode it back without transport:
                EncodingParams gpuParams;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    gpuParams = m_decodeParams;
                    gpuParams.isExternalSource = false;
                }
                bool bypassDecodeOk = false;
                DWORD bypassSehCode = decodeSharedMemSEH(m_spectralProcessor.get(), 
                                                         m_sendFrame.width, m_sendFrame.height, 
                                                         &gpuParams, &bypassDecodeOk);"""

new_codecTest = """            else if (m_settings.codecTest) {
                // codecTest: Encode HSV -> Decode HSV native loopback (no Spout/TD).
                // m_sendFrame was already populated by HSVEncoder::encode above.
                // Now we immediately decode it back without transport:
                EncodingParams gpuParams;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    gpuParams = m_decodeParams;
                }
                bool bypassDecodeOk = false;
                DWORD bypassSehCode = decodeSharedMemSEH(m_spectralProcessor.get(), 
                                                         m_sendFrame.width, m_sendFrame.height, 
                                                         &gpuParams, &bypassDecodeOk);"""

if old_codecTest in text:
    text = text.replace(old_codecTest, new_codecTest)
    with open("src/Application.cpp", "w", encoding="utf-8") as f:
        f.write(text)
    print("Replaced Application.cpp codecTest branch!")
else:
    print("Could not find old_codecTest in Application.cpp")
