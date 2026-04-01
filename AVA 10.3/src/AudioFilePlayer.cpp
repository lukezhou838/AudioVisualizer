// AudioFilePlayer.cpp
#include "AudioFilePlayer.h"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <cmath>

namespace avrt {

AudioFilePlayer::~AudioFilePlayer() {
    unload();
}

bool AudioFilePlayer::load(const std::string& path) {
    std::lock_guard<std::mutex> lock(m_mutex);

    // Close any existing file first
    if (m_sndFile) {
        sf_close(m_sndFile);
        m_sndFile = nullptr;
    }
    m_loaded.store(false, std::memory_order_release);
    m_rawLeft.clear();
    m_rawRight.clear();
    m_fracPos = 0.0;

    SF_INFO info{};
    m_sndFile = sf_open(path.c_str(), SFM_READ, &info);
    if (!m_sndFile) {
        std::cerr << "[AudioFilePlayer] Cannot open '" << path << "': "
                  << sf_strerror(nullptr) << "\n";
        return false;
    }

    m_path        = path;
    m_sampleRate  = info.samplerate;
    m_channels    = info.channels;
    m_totalFrames = info.frames;
    m_position.store(0, std::memory_order_relaxed);

    // Pre-load entire file into deinterleaved left/right buffers.
    // This enables accurate fractional-position resampling at read() time.
    const long long kMaxFrames = 10LL * 60 * 96000;   // ~10 min at 96 kHz
    long long framesToLoad = std::min(m_totalFrames, kMaxFrames);

    m_rawLeft.resize(static_cast<size_t>(framesToLoad), 0.0f);
    m_rawRight.resize(static_cast<size_t>(framesToLoad), 0.0f);

    // Temp interleaved buffer (read in chunks to avoid huge stack allocs)
    const int kChunk = 8192;
    std::vector<float> tmp(static_cast<size_t>(kChunk) * m_channels);
    long long loaded = 0;
    while (loaded < framesToLoad) {
        sf_count_t want = std::min((long long)kChunk, framesToLoad - loaded);
        sf_count_t got  = sf_readf_float(m_sndFile, tmp.data(), want);
        if (got <= 0) break;
        for (sf_count_t i = 0; i < got; ++i) {
            m_rawLeft [loaded + i] = tmp[i * m_channels + 0];
            m_rawRight[loaded + i] = (m_channels > 1) ? tmp[i * m_channels + 1]
                                                       : tmp[i * m_channels + 0];
        }
        loaded += got;
    }
    m_totalFrames = loaded;  // actual frames loaded (may be less if file read failed)

    sf_close(m_sndFile);
    m_sndFile = nullptr;

    if (m_targetSampleRate > 0 && m_targetSampleRate != m_sampleRate) {
        std::cout << "[AudioFilePlayer] Loaded '" << path << "' "
                  << info.samplerate << " Hz -> resampling to "
                  << m_targetSampleRate << " Hz ("
                  << m_channels << " ch, " << loaded << " native frames)\n";
    } else {
        std::cout << "[AudioFilePlayer] Loaded '" << path << "' "
                  << info.samplerate << " Hz, " << info.channels << " ch, "
                  << loaded << " frames\n";
    }

    m_loaded.store(true,  std::memory_order_release);
    m_playing.store(true, std::memory_order_relaxed);  // auto-play on load
    return true;
}

void AudioFilePlayer::unload() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_loaded.store(false, std::memory_order_release);
    m_playing.store(false, std::memory_order_relaxed);
    if (m_sndFile) {
        sf_close(m_sndFile);
        m_sndFile = nullptr;
    }
    m_rawLeft.clear();
    m_rawRight.clear();
    m_fracPos = 0.0;
    m_path.clear();
    m_sampleRate  = 0;
    m_channels    = 0;
    m_totalFrames = 0;
    m_position.store(0, std::memory_order_relaxed);
}

void AudioFilePlayer::seekToFrame(long long frame) {
    std::lock_guard<std::mutex> lock(m_mutex);
    long long clamped = std::max(0LL, std::min(frame, m_totalFrames));
    m_fracPos = static_cast<double>(clamped);
    m_position.store(clamped, std::memory_order_relaxed);
}

int AudioFilePlayer::read(float* outLeft, float* outRight, int numFrames) {
    if (!m_loaded.load(std::memory_order_acquire) ||
        !m_playing.load(std::memory_order_relaxed)) {
        std::fill(outLeft,  outLeft  + numFrames, 0.0f);
        std::fill(outRight, outRight + numFrames, 0.0f);
        return 0;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_rawLeft.empty() || m_totalFrames == 0) {
        std::fill(outLeft,  outLeft  + numFrames, 0.0f);
        std::fill(outRight, outRight + numFrames, 0.0f);
        return 0;
    }

    // Step: how many native file frames to advance per output sample.
    // = 1.0 when no resampling; = fileSR/targetSR otherwise.
    // e.g. 44100/48000 = 0.91875 (file compressed slightly to fit higher rate).
    double step = (m_targetSampleRate > 0 && m_targetSampleRate != m_sampleRate)
                  ? static_cast<double>(m_sampleRate) / m_targetSampleRate
                  : 1.0;

    bool looping = m_loop.load(std::memory_order_relaxed);
    int  written = 0;

    for (int o = 0; o < numFrames; ++o) {
        // Handle end-of-file
        if (m_fracPos >= static_cast<double>(m_totalFrames)) {
            if (looping) {
                m_fracPos = std::fmod(m_fracPos, static_cast<double>(m_totalFrames));
            } else {
                // Silence remaining samples and stop playback
                for (int j = o; j < numFrames; ++j) {
                    outLeft[j]  = 0.0f;
                    outRight[j] = 0.0f;
                }
                m_playing.store(false, std::memory_order_relaxed);
                m_position.store(m_totalFrames, std::memory_order_relaxed);
                return written;
            }
        }

        // Linear interpolation between adjacent native frames
        int    fi  = static_cast<int>(m_fracPos);
        double t   = m_fracPos - fi;
        int    fi1 = fi + 1;

        if (fi1 >= static_cast<int>(m_totalFrames)) {
            fi1 = looping ? 0 : fi;   // wrap around if looping, clamp otherwise
        }

        if (step == 1.0) {
            // Absolute bit-perfect bypass when no resampling is needed
            outLeft [o] = m_rawLeft [fi];
            outRight[o] = m_rawRight[fi];
        } else {
            outLeft [o] = static_cast<float>(m_rawLeft [fi] * (1.0 - t) + m_rawLeft [fi1] * t);
            outRight[o] = static_cast<float>(m_rawRight[fi] * (1.0 - t) + m_rawRight[fi1] * t);
        }

        m_fracPos += step;
        ++written;
    }

    m_position.store(static_cast<long long>(m_fracPos), std::memory_order_relaxed);
    return written;

}

} // namespace avrt
