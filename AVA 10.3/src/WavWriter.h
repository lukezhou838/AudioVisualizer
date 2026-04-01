#pragma once

#include <string>
#include <fstream>
#include <mutex>
#include <atomic>
#include <cstdint>

namespace avrt {

/**
 * Thread-safe WAV file writer for 32-bit float stereo audio.
 * 
 * Usage:
 *   WavWriter writer;
 *   writer.open("output.wav", 48000);
 *   writer.write(samples, numFrames);  // Can be called from audio thread
 *   writer.close();  // Or let destructor handle it
 */
class WavWriter {
public:
    WavWriter() = default;
    ~WavWriter();
    
    // Non-copyable, non-movable (owns file handle)
    WavWriter(const WavWriter&) = delete;
    WavWriter& operator=(const WavWriter&) = delete;
    WavWriter(WavWriter&&) = delete;
    WavWriter& operator=(WavWriter&&) = delete;
    
    /**
     * Open a WAV file for writing.
     * @param filename Path to the output WAV file
     * @param sampleRate Sample rate in Hz (e.g., 48000)
     * @param channels Number of channels (default: 2 for stereo)
     * @return true if file was opened successfully
     */
    bool open(const std::string& filename, int sampleRate, int channels = 2);
    
    /**
     * Write interleaved float samples to the WAV file.
     * Thread-safe - can be called from audio callback.
     * @param samples Pointer to interleaved float samples
     * @param numFrames Number of frames (samples per channel)
     */
    void write(const float* samples, int numFrames);
    
    /**
     * Close the file and finalize the WAV header.
     * Called automatically by destructor if not called explicitly.
     */
    void close();
    
    /**
     * Check if the file is currently open.
     */
    bool isOpen() const { return m_isOpen.load(std::memory_order_acquire); }
    
    /**
     * Get the number of samples written so far.
     */
    uint64_t getSamplesWritten() const { return m_samplesWritten.load(std::memory_order_relaxed); }

private:
    // Write the WAV header (called on open)
    void writeHeader();
    
    // Update the header with final sizes (called on close)
    void finalizeHeader();
    
    std::ofstream m_file;
    std::mutex m_mutex;
    std::atomic<bool> m_isOpen{false};
    std::atomic<uint64_t> m_samplesWritten{0};
    
    int m_sampleRate = 48000;
    int m_channels = 2;
    int m_bitsPerSample = 32;
    
    // Position of data size field for updating on close
    std::streampos m_dataSizePos;
    
    // Periodic header update: samples written at last header flush
    uint64_t m_lastHeaderUpdate{0};
    static constexpr uint64_t HEADER_UPDATE_INTERVAL = 96000; // ~1 sec at 48kHz stereo
};

} // namespace avrt
