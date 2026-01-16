#pragma once

#include "SpectralProcessor.h"
#include <string>
#include <mutex>
#include <memory>

// Forward declarations for Spout classes
class spoutDX;

class SpoutBridge
{
public:
    SpoutBridge();
    ~SpoutBridge();
    
    // Initialize with image dimensions and sender/receiver names
    bool initialize(int width, int height, 
                    const std::string& senderName,
                    const std::string& receiverName);
    
    // Shutdown and release resources
    void shutdown();
    
    // Check if connected
    bool isConnected() const { return m_initialized; }
    bool isSenderActive() const { return m_senderActive; }
    bool isReceiverActive() const { return m_receiverActive; }
    
    // Get status string for UI
    std::string getStatusString() const;
    
    // Get current dimensions
    int getWidth() const { return m_width; }
    int getHeight() const { return m_height; }
    
    // Send frame to TouchDesigner
    bool sendFrame(const SpectralFrame& frame);
    
    // Receive processed frame from TouchDesigner
    // Returns true if a new frame was received
    bool receiveFrame(SpectralFrame& frame);
    
private:
    // SpoutDX instances (DirectX-only, no OpenGL needed)
    std::unique_ptr<spoutDX> m_spoutSender;
    std::unique_ptr<spoutDX> m_spoutReceiver;
    
    // Configuration
    int m_width = 256;
    int m_height = 256;
    std::string m_senderName;
    std::string m_receiverName;
    
    // State
    bool m_initialized = false;
    bool m_senderActive = false;
    bool m_senderCreated = false;
    bool m_receiverActive = false;
    bool m_lastSendResult = false;
    
    // Stats for diagnostics
    uint64_t m_sendAttempts = 0;
    uint64_t m_sendSuccesses = 0;
    
    // Float pixel buffers for 32-bit float Spout transmission
    std::vector<float> m_sendBuffer;
    std::vector<float> m_receiveBuffer;
    
    // Byte buffer for receive (SpoutDX ReceiveImage uses bytes)
    std::vector<unsigned char> m_receiveByteBuffer;
    
    // Thread safety
    mutable std::mutex m_mutex;
};
