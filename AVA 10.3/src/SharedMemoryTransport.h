#pragma once

#include "Types.h"
#include <string>
#include <memory>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace avrt {

// Shared memory header (stored at the beginning of shared memory)
struct SharedMemoryHeader {
    uint32_t magic;           // Magic number for validation
    uint32_t version;         // Protocol version
    uint32_t width;           // Image width
    uint32_t height;          // Image height
    uint32_t format;          // Pixel format (always RGBA float32)
    uint64_t frameNumber;     // Frame counter
    double timestamp;         // Frame timestamp
    uint32_t dataReady;       // Flag: 1 = new data available
    uint32_t reserved[5];     // Reserved for future use
};

static constexpr uint32_t SHMEM_MAGIC = 0x41565254;  // "AVRT"
static constexpr uint32_t SHMEM_VERSION = 1;

class SharedMemoryTransport {
public:
    SharedMemoryTransport();
    ~SharedMemoryTransport();
    
    // Initialize sender (creates shared memory)
    bool initializeSender(const std::string& name, int width, int height);
    
    // Initialize receiver (opens existing shared memory)
    bool initializeReceiver(const std::string& name);
    
    // Shutdown
    void shutdown();
    
    // Send frame (for sender)
    bool sendFrame(const VisualFrame& frame);
    
    // Receive frame (for receiver)
    // Returns true if new frame available
    bool receiveFrame(VisualFrame& frame);
    
    // Check connection status
    bool isConnected() const { return m_connected; }
    bool hasNewFrame() const;
    
    // Get info
    int getWidth() const { return m_width; }
    int getHeight() const { return m_height; }
    uint64_t getFrameNumber() const { return m_frameNumber; }

private:
    HANDLE m_hMapFile = nullptr;
    void* m_pBuffer = nullptr;
    SharedMemoryHeader* m_pHeader = nullptr;
    float* m_pPixelData = nullptr;
    
    std::string m_name;
    int m_width = 0;
    int m_height = 0;
    size_t m_dataSize = 0;
    size_t m_mappedSize = 0;  // Total bytes of the live MapViewOfFile region
    uint64_t m_frameNumber = 0;
    uint64_t m_lastReceivedFrame = 0;
    
    bool m_isSender = false;
    bool m_connected = false;
};

} // namespace avrt
