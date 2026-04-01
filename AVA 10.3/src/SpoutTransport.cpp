#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "SpoutTransport.h"

// Include Spout SDK
#include "SpoutDX.h"
#include <iostream>
#include <algorithm>
#include <cstring>
#include <cmath>

// Include D3D11 for texture creation
#include <d3d11.h>



namespace avrt {

SpoutTransport::SpoutTransport() = default;

SpoutTransport::~SpoutTransport() {
    shutdown();
}

bool SpoutTransport::initializeSender(const std::string& name, int width, int height) {
    m_senderName = name;
    m_width = width;
    m_height = height;
    
    try {
        m_sender = std::make_unique<spoutDX>();
        
        if (!m_sender->OpenDirectX11()) {
            std::cerr << "Spout Sender: Failed to open DirectX 11" << std::endl;
            m_sender.reset();
            return false;
        }
        
        // Use 32-bit float RGBA format for lossless data transfer
        // DXGI_FORMAT_R32G32B32A32_FLOAT = 2
        m_sender->SetSenderFormat(DXGI_FORMAT_R32G32B32A32_FLOAT);
        
        // Set sender name - this creates the sender
        if (!m_sender->SetSenderName(name.c_str())) {
            std::cerr << "Spout Sender: Failed to set sender name: " << name << std::endl;
            m_sender.reset();
            return false;
        }
        
        // Get the actual name that Spout assigned
        const char* actualName = m_sender->GetName();
        if (actualName && strlen(actualName) > 0) {
            m_senderName = actualName;
            if (m_senderName != name) {
                std::cout << "Spout Sender: Note - requested name '" << name 
                          << "' was taken, using: " << m_senderName << std::endl;
            }
        }
        
        // Create D3D11 staging texture for uploading float data
        ID3D11Device* device = m_sender->GetDX11Device();
        if (!device) {
            std::cerr << "Spout Sender: Failed to get D3D11 device" << std::endl;
            m_sender.reset();
            return false;
        }
        
        // Create the texture for sending
        if (!m_sender->CreateDX11texture(device, width, height, 
                                          DXGI_FORMAT_R32G32B32A32_FLOAT,
                                          &m_pSendTexture)) {
            std::cerr << "Spout Sender: Failed to create send texture" << std::endl;
            m_sender.reset();
            return false;
        }
        
        m_senderConnected = true;
        std::cout << "Spout sender initialized: " << m_senderName 
                  << " (" << width << "x" << height << ", RGBA32F)" << std::endl;
        
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "Spout Sender: Exception: " << e.what() << std::endl;
        return false;
    }
}

bool SpoutTransport::initializeReceiver(const std::string& name) {
    m_receiverName = name;
    
    try {
        m_receiver = std::make_unique<spoutDX>();
        
        if (!m_receiver->OpenDirectX11()) {
            std::cerr << "Spout Receiver: Failed to open DirectX 11" << std::endl;
            m_receiver.reset();
            return false;
        }
        
        // Set receiver to look for specific sender name
        m_receiver->SetReceiverName(name.c_str());
        
        m_receiverConnected = false;
        
        std::cout << "Spout receiver configured to listen for: " << name << std::endl;
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "Spout Receiver: Exception: " << e.what() << std::endl;
        return false;
    }
}

void SpoutTransport::shutdown() {
    // Release sender texture
    if (m_pSendTexture) {
        m_pSendTexture->Release();
        m_pSendTexture = nullptr;
    }

    // Release persistent staging texture
    if (m_pReceiveTexture) {
        m_pReceiveTexture->Release();
        m_pReceiveTexture = nullptr;
        m_receiveWidth = 0;
        m_receiveHeight = 0;
    }
    
    if (m_sender) {
        try {
            m_sender->ReleaseSender();
            m_sender->CloseDirectX11();
        }
        catch (...) {}
        m_sender.reset();
    }
    
    if (m_receiver) {
        try {
            m_receiver->ReleaseReceiver();
            m_receiver->CloseDirectX11();
        }
        catch (...) {}
        m_receiver.reset();
    }
    
    m_senderConnected = false;
    m_receiverConnected = false;
}

bool SpoutTransport::sendFrame(const VisualFrame& frame) {
    if (!m_sender || !m_pSendTexture) return false;
    
    try {
        ID3D11Device* device = m_sender->GetDX11Device();
        ID3D11DeviceContext* context = m_sender->GetDX11Context();
        if (!device || !context) return false;
        
        // Check if texture needs to be resized
        if (frame.width != m_width || frame.height != m_height) {
            // Release old texture
            if (m_pSendTexture) {
                m_pSendTexture->Release();
                m_pSendTexture = nullptr;
            }
            
            // Create new texture with correct size
            if (!m_sender->CreateDX11texture(device, frame.width, frame.height, 
                                              DXGI_FORMAT_R32G32B32A32_FLOAT,
                                              &m_pSendTexture)) {
                std::cerr << "Spout Sender: Failed to resize texture to " 
                          << frame.width << "x" << frame.height << std::endl;
                return false;
            }
            
            m_width = frame.width;
            m_height = frame.height;
            std::cout << "Spout sender texture resized to: " << m_width << "x" << m_height << std::endl;
        }
        
        // Update the texture directly with frame data (no Y-flip needed)
        // Row pitch is width * 4 floats * 4 bytes = width * 16
        unsigned int rowPitch = frame.width * 4 * sizeof(float);
        
        context->UpdateSubresource(
            m_pSendTexture,
            0,  // Subresource
            nullptr,  // Full texture update
            frame.pixels.data(),
            rowPitch,
            0  // Depth pitch (not used for 2D)
        );
        
        // Send the texture via Spout
        bool result = m_sender->SendTexture(m_pSendTexture);
        
        if (result) {
            m_framesSent++;
            m_senderConnected = true;
        }
        
        return result;
    }
    catch (const std::exception& e) {
        std::cerr << "Spout Sender: Exception in sendFrame: " << e.what() << std::endl;
        return false;
    }
    catch (...) {
        return false;
    }
}

bool SpoutTransport::receiveFrame(VisualFrame& frame) {
    if (!m_receiver) return false;
    
    try {
        // Try to receive - this updates internal state
        if (!m_receiver->ReceiveTexture()) {
            m_receiverConnected = false;
            return false;
        }
        
        // Check if actually connected to a sender
        if (!m_receiver->IsConnected()) {
            m_receiverConnected = false;
            return false;
        }
        
        m_receiverConnected = true;
        
        // Get sender info
        unsigned int senderWidth = m_receiver->GetSenderWidth();
        unsigned int senderHeight = m_receiver->GetSenderHeight();
        DXGI_FORMAT senderFormat = m_receiver->GetSenderFormat();
        
        // One-time diagnostic: log the texture format TD sends back
        static bool formatLogged = false;
        if (!formatLogged) {
            const char* fmtName = "UNKNOWN";
            if (senderFormat == DXGI_FORMAT_R32G32B32A32_FLOAT) fmtName = "R32G32B32A32_FLOAT (32-bit)";
            else if (senderFormat == DXGI_FORMAT_B8G8R8A8_UNORM) fmtName = "B8G8R8A8_UNORM (8-bit)";
            else if (senderFormat == DXGI_FORMAT_R8G8B8A8_UNORM) fmtName = "R8G8B8A8_UNORM (8-bit)";
            else if (senderFormat == DXGI_FORMAT_R16G16B16A16_FLOAT) fmtName = "R16G16B16A16_FLOAT (16-bit)";
            std::cout << "[SpoutTransport] Received texture format from sender: " 
                      << fmtName << " (DXGI_FORMAT=" << static_cast<int>(senderFormat) << ")" << std::endl;
            formatLogged = true;
        }
        
        if (senderWidth == 0 || senderHeight == 0) {
            return false;
        }
        
        // Resize frame if needed
        frame.resize(senderWidth, senderHeight);
        
        // Get the received texture
        ID3D11Texture2D* pReceivedTexture = m_receiver->GetSenderTexture();
        if (!pReceivedTexture) {
            return false;
        }
        
        ID3D11Device* device = m_receiver->GetDX11Device();
        ID3D11DeviceContext* context = m_receiver->GetDX11Context();
        if (!device || !context) return false;
        
        // Reuse or (re)create persistent staging texture when dimensions change
        if (!m_pReceiveTexture ||
            static_cast<int>(senderWidth)  != m_receiveWidth ||
            static_cast<int>(senderHeight) != m_receiveHeight)
        {
            if (m_pReceiveTexture) {
                m_pReceiveTexture->Release();
                m_pReceiveTexture = nullptr;
            }

            D3D11_TEXTURE2D_DESC stagingDesc;
            pReceivedTexture->GetDesc(&stagingDesc);
            stagingDesc.Usage          = D3D11_USAGE_STAGING;
            stagingDesc.BindFlags      = 0;
            stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            stagingDesc.MiscFlags      = 0;

            HRESULT hr = device->CreateTexture2D(&stagingDesc, nullptr, &m_pReceiveTexture);
            if (FAILED(hr) || !m_pReceiveTexture) {
                return false;
            }

            m_receiveWidth  = static_cast<int>(senderWidth);
            m_receiveHeight = static_cast<int>(senderHeight);
        }
        
        // Copy from received texture to persistent staging
        context->CopyResource(m_pReceiveTexture, pReceivedTexture);
        
        // Map the staging texture to read data
        D3D11_MAPPED_SUBRESOURCE mapped;
        HRESULT hr = context->Map(m_pReceiveTexture, 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr)) {
            return false;
        }
        
        // Check format and copy appropriately
        if (senderFormat == DXGI_FORMAT_R32G32B32A32_FLOAT) {
            // Direct float copy
            const float* src = static_cast<const float*>(mapped.pData);
            float* dst = frame.pixels.data();
            
            for (unsigned int y = 0; y < senderHeight; ++y) {
                const float* srcRow = reinterpret_cast<const float*>(
                    static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch);
                memcpy(dst + y * senderWidth * 4, srcRow, senderWidth * 4 * sizeof(float));
            }
        }
        else if (senderFormat == DXGI_FORMAT_B8G8R8A8_UNORM || 
                 senderFormat == DXGI_FORMAT_R8G8B8A8_UNORM) {
            // Convert from 8-bit to float
            const uint8_t* src = static_cast<const uint8_t*>(mapped.pData);
            float* dst = frame.pixels.data();
            
            bool isBGRA = (senderFormat == DXGI_FORMAT_B8G8R8A8_UNORM);
            
            for (unsigned int y = 0; y < senderHeight; ++y) {
                const uint8_t* srcRow = static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch;
                float* dstRow = dst + y * senderWidth * 4;
                
                for (unsigned int x = 0; x < senderWidth; ++x) {
                    if (isBGRA) {
                        dstRow[x * 4 + 0] = srcRow[x * 4 + 2] / 255.0f;  // R from B
                        dstRow[x * 4 + 1] = srcRow[x * 4 + 1] / 255.0f;  // G
                        dstRow[x * 4 + 2] = srcRow[x * 4 + 0] / 255.0f;  // B from R
                        dstRow[x * 4 + 3] = srcRow[x * 4 + 3] / 255.0f;  // A
                    } else {
                        dstRow[x * 4 + 0] = srcRow[x * 4 + 0] / 255.0f;
                        dstRow[x * 4 + 1] = srcRow[x * 4 + 1] / 255.0f;
                        dstRow[x * 4 + 2] = srcRow[x * 4 + 2] / 255.0f;
                        dstRow[x * 4 + 3] = srcRow[x * 4 + 3] / 255.0f;
                    }
                }
            }
        }
        else {
            // Unsupported format
            context->Unmap(m_pReceiveTexture, 0);
            return false;
        }
        
        context->Unmap(m_pReceiveTexture, 0);
        
        m_framesReceived++;
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "Spout Receiver: Exception in receiveFrame: " << e.what() << std::endl;
        return false;
    }
    catch (...) {
        return false;
    }
}

std::vector<std::string> SpoutTransport::listSenders() {
    std::vector<std::string> senders;
    
    try {
        spoutDX temp;
        if (temp.OpenDirectX11()) {
            int count = temp.GetSenderCount();
            for (int i = 0; i < count; ++i) {
                char name[256] = {0};
                if (temp.GetSender(i, name, 256)) {
                    senders.push_back(name);
                }
            }
            temp.CloseDirectX11();
        }
    }
    catch (...) {}
    
    return senders;
}

std::string SpoutTransport::getActualSenderName() const {
    if (m_sender) {
        const char* name = m_sender->GetName();
        if (name && strlen(name) > 0) {
            return std::string(name);
        }
    }
    return m_senderName;
}

} // namespace avrt
