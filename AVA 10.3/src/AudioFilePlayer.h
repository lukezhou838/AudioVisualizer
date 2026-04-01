#pragma once
// AudioFilePlayer.h
// Reads PCM audio from a file (WAV/FLAC/OGG/etc.) via libsndfile.
// Exposes a read() interface identical to the ring-buffer feed so Application.cpp
// can swap between live input and file playback with a single flag.
//
// Thread safety: All public methods except read() are called from the GUI/main
//                thread; read() is called from the audio processing thread.
//                A std::mutex guards concurrent access.

#include <string>
#include <vector>
#include <mutex>
#include <atomic>
#include <sndfile.h>

namespace avrt {

class AudioFilePlayer {
public:
    AudioFilePlayer() = default;
    ~AudioFilePlayer();

    // Open a file for playback.  Returns true on success.
    // Resamples on-the-fly to targetSampleRate if set (see setTargetSampleRate).
    bool load(const std::string& path);

    // Set the sample rate the engine runs at.  Must be called before load().
    // When the file's native rate differs from this, samples are linearly
    // resampled so playback is the correct pitch.
    void setTargetSampleRate(int rate) { m_targetSampleRate = rate; }

    // Close and release the current file.
    void unload();

    // Returns true if a file is open and ready to play.
    bool isLoaded() const { return m_loaded.load(std::memory_order_acquire); }

    // Returns the sample rate of the loaded file (0 if no file).
    int getSampleRate()  const { return m_sampleRate; }

    // Returns the number of channels in the loaded file.
    int getChannels()    const { return m_channels; }

    // Returns total frames in the file.
    long long getTotalFrames() const { return m_totalFrames; }

    // Returns current playback position in frames.
    long long getPosition()    const { return m_position.load(std::memory_order_relaxed); }

    // Returns the file path.
    const std::string& getPath() const { return m_path; }

    // Loop playback when the file ends.
    void setLoop(bool loop)  { m_loop.store(loop, std::memory_order_relaxed); }
    bool getLoop() const     { return m_loop.load(std::memory_order_relaxed); }

    // Stop/resume without closing the file.
    void setPlaying(bool play) { m_playing.store(play, std::memory_order_relaxed); }
    bool isPlaying() const     { return m_playing.load(std::memory_order_relaxed); }

    // Seek to frame position.
    void seekToFrame(long long frame);

    // Read `numFrames` stereo frames (interleaved L,R) into outLeft and outRight.
    // If the file is mono, both channels get the same sample.
    // Returns the number of frames actually read (may be less at EOF if !loop).
    // If not loaded/playing, fills buffers with silence and returns 0.
    int read(float* outLeft, float* outRight, int numFrames);

private:
    SNDFILE*           m_sndFile  = nullptr;
    std::vector<float> m_readBuf;   // interleaved staging buffer (used only during load)

    // Pre-loaded deinterleaved audio at the file's native sample rate.
    // Empty when the file could not be fully buffered.
    std::vector<float> m_rawLeft;
    std::vector<float> m_rawRight;

    std::string m_path;
    int         m_sampleRate       = 0;   // file's native sample rate
    int         m_targetSampleRate = 0;   // engine rate (set via setTargetSampleRate)
    int         m_channels         = 0;
    long long   m_totalFrames      = 0;   // native file frames (for duration display)

    // Fractional read position in native file frames (advances by step per output sample)
    double m_fracPos = 0.0;

    std::atomic<long long> m_position{0};
    std::atomic<bool>      m_loop{true};
    std::atomic<bool>      m_playing{false};
    std::atomic<bool>      m_loaded{false};

    mutable std::mutex m_mutex;
};

} // namespace avrt
