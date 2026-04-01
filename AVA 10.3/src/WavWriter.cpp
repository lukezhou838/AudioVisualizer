#include "WavWriter.h"
#include <iostream>
#include <cstring>

namespace avrt {

WavWriter::~WavWriter() {
    close();
}

bool WavWriter::open(const std::string& filename, int sampleRate, int channels) {
    std::lock_guard<std::mutex> lock(m_mutex);
    
    if (m_isOpen.load(std::memory_order_acquire)) {
        std::cerr << "WavWriter: File already open, closing first\n";
        // Close without lock (we already have it)
        if (m_file.is_open()) {
            finalizeHeader();
            m_file.close();
        }
        m_isOpen.store(false, std::memory_order_release);
    }
    
    m_sampleRate = sampleRate;
    m_channels = channels;
    m_bitsPerSample = 32;
    m_samplesWritten.store(0, std::memory_order_relaxed);
    
    m_file.open(filename, std::ios::binary | std::ios::trunc);
    if (!m_file.is_open()) {
        std::cerr << "WavWriter: Failed to open file: " << filename << "\n";
        return false;
    }
    
    writeHeader();
    m_isOpen.store(true, std::memory_order_release);
    
    std::cout << "WavWriter: Recording to " << filename 
              << " (" << sampleRate << " Hz, " << channels << " channels, 32-bit float)\n";
    
    return true;
}

void WavWriter::write(const float* samples, int numFrames) {
    if (!m_isOpen.load(std::memory_order_acquire)) {
        return;
    }
    
    std::lock_guard<std::mutex> lock(m_mutex);
    
    if (!m_file.is_open()) {
        return;
    }
    
    int numSamples = numFrames * m_channels;
    m_file.write(reinterpret_cast<const char*>(samples), numSamples * sizeof(float));
    uint64_t total = m_samplesWritten.fetch_add(numSamples, std::memory_order_relaxed) + numSamples;
    
    // Periodically update the WAV header and flush so that even a hard
    // kill (Stop-Process / TerminateProcess) leaves a valid file.
    if (total - m_lastHeaderUpdate >= HEADER_UPDATE_INTERVAL) {
        finalizeHeader();
        m_file.flush();
        m_lastHeaderUpdate = total;
    }
}

void WavWriter::close() {
    std::lock_guard<std::mutex> lock(m_mutex);
    
    if (!m_isOpen.load(std::memory_order_acquire)) {
        return;
    }
    
    if (m_file.is_open()) {
        finalizeHeader();
        m_file.close();
        
        uint64_t samples = m_samplesWritten.load(std::memory_order_relaxed);
        double duration = static_cast<double>(samples) / m_channels / m_sampleRate;
        std::cout << "WavWriter: Closed file - " << samples << " samples written ("
                  << duration << " seconds)\n";
    }
    
    m_isOpen.store(false, std::memory_order_release);
}

void WavWriter::writeHeader() {
    // WAV file format for 32-bit float PCM
    // Reference: http://soundfile.sapp.org/doc/WaveFormat/
    
    // RIFF header
    m_file.write("RIFF", 4);
    uint32_t fileSize = 0;  // Placeholder, updated in finalizeHeader
    m_file.write(reinterpret_cast<const char*>(&fileSize), 4);
    m_file.write("WAVE", 4);
    
    // Format chunk
    m_file.write("fmt ", 4);
    uint32_t fmtChunkSize = 16;
    m_file.write(reinterpret_cast<const char*>(&fmtChunkSize), 4);
    
    uint16_t audioFormat = 3;  // IEEE float
    m_file.write(reinterpret_cast<const char*>(&audioFormat), 2);
    
    uint16_t numChannels = static_cast<uint16_t>(m_channels);
    m_file.write(reinterpret_cast<const char*>(&numChannels), 2);
    
    uint32_t sampleRate = static_cast<uint32_t>(m_sampleRate);
    m_file.write(reinterpret_cast<const char*>(&sampleRate), 4);
    
    uint32_t byteRate = sampleRate * m_channels * (m_bitsPerSample / 8);
    m_file.write(reinterpret_cast<const char*>(&byteRate), 4);
    
    uint16_t blockAlign = static_cast<uint16_t>(m_channels * (m_bitsPerSample / 8));
    m_file.write(reinterpret_cast<const char*>(&blockAlign), 2);
    
    uint16_t bitsPerSample = static_cast<uint16_t>(m_bitsPerSample);
    m_file.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
    
    // Data chunk header
    m_file.write("data", 4);
    m_dataSizePos = m_file.tellp();  // Remember position for updating later
    uint32_t dataSize = 0;  // Placeholder, updated in finalizeHeader
    m_file.write(reinterpret_cast<const char*>(&dataSize), 4);
}

void WavWriter::finalizeHeader() {
    if (!m_file.is_open()) {
        return;
    }
    
    // Calculate final sizes
    uint64_t totalSamples = m_samplesWritten.load(std::memory_order_relaxed);
    uint32_t dataSize = static_cast<uint32_t>(totalSamples * sizeof(float));
    uint32_t fileSize = dataSize + 36;  // 36 = header size before data chunk
    
    // Update RIFF chunk size (at offset 4)
    m_file.seekp(4, std::ios::beg);
    m_file.write(reinterpret_cast<const char*>(&fileSize), 4);
    
    // Update data chunk size
    m_file.seekp(m_dataSizePos, std::ios::beg);
    m_file.write(reinterpret_cast<const char*>(&dataSize), 4);
    
    // Seek to end
    m_file.seekp(0, std::ios::end);
}

} // namespace avrt
