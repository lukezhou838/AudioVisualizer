#include "SharedMemoryTransport.h"
#include <iostream>
#include <cstring>

namespace avrt {

SharedMemoryTransport::SharedMemoryTransport() = default;

SharedMemoryTransport::~SharedMemoryTransport() {
    shutdown();
}

bool SharedMemoryTransport::initializeSender(const std::string& name, int width, int height) {
    shutdown();
    
    m_name = name;
    m_width = width;
    m_height = height;
    m_isSender = true;
    
    // Calculate required size
    size_t headerSize = sizeof(SharedMemoryHeader);
    m_dataSize = static_cast<size_t>(width) * height * 4 * sizeof(float);
    size_t totalSize = headerSize + m_dataSize;
    
    // Create shared memory
    std::wstring wname(name.begin(), name.end());
    m_hMapFile = CreateFileMappingW(
        INVALID_HANDLE_VALUE,
        nullptr,
        PAGE_READWRITE,
        0,
        static_cast<DWORD>(totalSize),
        wname.c_str()
    );
    
    if (!m_hMapFile) {
        std::cerr << "SharedMemory: Failed to create file mapping: " << GetLastError() << std::endl;
        return false;
    }
    
    // Map view
    m_pBuffer = MapViewOfFile(
        m_hMapFile,
        FILE_MAP_ALL_ACCESS,
        0, 0,
        totalSize
    );
    
    if (!m_pBuffer) {
        std::cerr << "SharedMemory: Failed to map view: " << GetLastError() << std::endl;
        CloseHandle(m_hMapFile);
        m_hMapFile = nullptr;
        return false;
    }
    
    // Set up pointers
    m_pHeader = reinterpret_cast<SharedMemoryHeader*>(m_pBuffer);
    m_pPixelData = reinterpret_cast<float*>(
        static_cast<uint8_t*>(m_pBuffer) + headerSize
    );
    
    // Initialize header
    m_pHeader->magic = SHMEM_MAGIC;
    m_pHeader->version = SHMEM_VERSION;
    m_pHeader->width = width;
    m_pHeader->height = height;
    m_pHeader->format = 0;  // RGBA float32
    m_pHeader->frameNumber = 0;
    m_pHeader->timestamp = 0;
    m_pHeader->dataReady = 0;
    
    m_connected = true;
    m_frameNumber = 0;
    
    std::cout << "SharedMemory sender created: " << name 
              << " (" << width << "x" << height << ")" << std::endl;
    
    return true;
}

bool SharedMemoryTransport::initializeReceiver(const std::string& name) {
    shutdown();
    
    m_name = name;
    m_isSender = false;
    
    // Open existing shared memory
    std::wstring wname(name.begin(), name.end());
    m_hMapFile = OpenFileMappingW(
        FILE_MAP_ALL_ACCESS,
        FALSE,
        wname.c_str()
    );
    
    if (!m_hMapFile) {
        // Not an error - sender might not be running yet
        return false;
    }
    
    // Map view (just header first to get dimensions)
    m_pBuffer = MapViewOfFile(
        m_hMapFile,
        FILE_MAP_ALL_ACCESS,
        0, 0,
        sizeof(SharedMemoryHeader)
    );
    
    if (!m_pBuffer) {
        CloseHandle(m_hMapFile);
        m_hMapFile = nullptr;
        return false;
    }
    
    // Validate header
    m_pHeader = reinterpret_cast<SharedMemoryHeader*>(m_pBuffer);
    
    if (m_pHeader->magic != SHMEM_MAGIC) {
        // Silently fail - sender likely not ready or different format
        UnmapViewOfFile(m_pBuffer);
        CloseHandle(m_hMapFile);
        m_pBuffer = nullptr;
        m_hMapFile = nullptr;
        return false;
    }
    
    m_width = m_pHeader->width;
    m_height = m_pHeader->height;
    
    // Unmap and remap with full size
    UnmapViewOfFile(m_pBuffer);
    
    size_t headerSize = sizeof(SharedMemoryHeader);
    m_dataSize = static_cast<size_t>(m_width) * m_height * 4 * sizeof(float);
    size_t totalSize = headerSize + m_dataSize;
    
    m_pBuffer = MapViewOfFile(
        m_hMapFile,
        FILE_MAP_ALL_ACCESS,
        0, 0,
        totalSize
    );
    
    if (!m_pBuffer) {
        CloseHandle(m_hMapFile);
        m_hMapFile = nullptr;
        return false;
    }
    
    m_pHeader = reinterpret_cast<SharedMemoryHeader*>(m_pBuffer);
    m_pPixelData = reinterpret_cast<float*>(
        static_cast<uint8_t*>(m_pBuffer) + headerSize
    );
    
    m_connected = true;
    m_lastReceivedFrame = 0;
    
    std::cout << "SharedMemory receiver connected: " << name 
              << " (" << m_width << "x" << m_height << ")" << std::endl;
    
    return true;
}

void SharedMemoryTransport::shutdown() {
    if (m_pBuffer) {
        UnmapViewOfFile(m_pBuffer);
        m_pBuffer = nullptr;
    }
    
    if (m_hMapFile) {
        CloseHandle(m_hMapFile);
        m_hMapFile = nullptr;
    }
    
    m_pHeader = nullptr;
    m_pPixelData = nullptr;
    m_connected = false;
}

bool SharedMemoryTransport::sendFrame(const VisualFrame& frame) {
    if (!m_connected || !m_isSender || !m_pPixelData) return false;
    
    // Validate frame size (silent)
    if (frame.width != m_width || frame.height != m_height) {
        return false;
    }
    
    // Copy pixel data
    size_t pixelCount = static_cast<size_t>(m_width) * m_height * 4;
    std::memcpy(m_pPixelData, frame.pixels.data(), pixelCount * sizeof(float));
    
    // Update header (use memory barriers for thread safety)
    m_frameNumber++;
    m_pHeader->frameNumber = m_frameNumber;
    m_pHeader->timestamp = frame.timestamp;
    
    // Signal data ready (write this last)
    MemoryBarrier();
    m_pHeader->dataReady = 1;
    
    return true;
}

bool SharedMemoryTransport::receiveFrame(VisualFrame& frame) {
    if (!m_connected || m_isSender || !m_pPixelData) return false;
    
    // Check if new frame available
    if (!m_pHeader->dataReady) return false;
    if (m_pHeader->frameNumber == m_lastReceivedFrame) return false;
    
    // Memory barrier before reading
    MemoryBarrier();
    
    // Resize frame if needed
    if (frame.width != m_width || frame.height != m_height) {
        frame.resize(m_width, m_height);
    }
    
    // Copy pixel data
    size_t pixelCount = static_cast<size_t>(m_width) * m_height * 4;
    std::memcpy(frame.pixels.data(), m_pPixelData, pixelCount * sizeof(float));
    
    frame.timestamp = m_pHeader->timestamp;
    m_lastReceivedFrame = m_pHeader->frameNumber;
    
    return true;
}

bool SharedMemoryTransport::hasNewFrame() const {
    if (!m_connected || m_isSender || !m_pHeader) return false;
    return m_pHeader->dataReady && m_pHeader->frameNumber != m_lastReceivedFrame;
}

} // namespace avrt
