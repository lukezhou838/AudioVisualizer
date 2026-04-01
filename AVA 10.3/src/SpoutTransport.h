#pragma once

#include "Types.h"
#include <string>
#include <memory>

// Forward declarations for Spout
class spoutDX;

// Forward declarations for D3D11
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Texture2D;

namespace avrt {

class SpoutTransport {
public:
    SpoutTransport();
    ~SpoutTransport();
    
    // Initialize sender
    bool initializeSender(const std::string& name, int width, int height);
    
    // Initialize receiver
    bool initializeReceiver(const std::string& name);
    
    // Shutdown
    void shutdown();
    
    // Send frame
    bool sendFrame(const VisualFrame& frame);
    
    // Receive a frame from the Spout return sender.
    // Returns CPU pixels in frame.pixels; caller passes them to decodeSharedMemSEH for GPU decode.
    bool receiveFrame(VisualFrame& frame);
    
    // Status
    bool isSenderConnected() const { return m_senderConnected; }
    bool isReceiverConnected() const { return m_receiverConnected; }
    
    // List available Spout senders
    static std::vector<std::string> listSenders();
    
    // Get the actual sender name (may differ from requested if name was taken)
    std::string getActualSenderName() const;
    
    // Get info
    int getWidth() const { return m_width; }
    int getHeight() const { return m_height; }
    uint64_t getFramesSent() const { return m_framesSent; }
    uint64_t getFramesReceived() const { return m_framesReceived; }

private:
    std::unique_ptr<spoutDX> m_sender;
    std::unique_ptr<spoutDX> m_receiver;
    
    // D3D11 resources for 32-bit float textures
    ID3D11Device* m_pDevice = nullptr;
    ID3D11DeviceContext* m_pContext = nullptr;
    ID3D11Texture2D* m_pSendTexture = nullptr;

    // Persistent staging texture for CPU readback (avoids per-frame create/destroy)
    ID3D11Texture2D* m_pReceiveTexture = nullptr;
    int m_receiveWidth = 0;
    int m_receiveHeight = 0;

    // (D3D11/CUDA interop removed: Spout uses keyed-mutex textures that cannot be
    //  registered with cudaGraphicsD3D11RegisterResource. Receive via CPU staging.)
    
    std::string m_senderName;
    std::string m_receiverName;
    
    int m_width = 0;
    int m_height = 0;
    
    bool m_senderConnected = false;
    bool m_receiverConnected = false;
    
    uint64_t m_framesSent = 0;
    uint64_t m_framesReceived = 0;
    
    // Buffers for Spout (needs BGRA byte format internally)
    std::vector<unsigned char> m_sendByteBuffer;
    std::vector<unsigned char> m_receiveByteBuffer;
};

} // namespace avrt
