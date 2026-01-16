#include "SpoutBridge.h"
#include "Logger.h"

// SpoutDX - DirectX-only Spout (no OpenGL required)
#include "SpoutDX.h"
#include "SpoutUtils.h"
#include <dxgi.h>
#include <d3d11.h>
#include <cstring>  // for std::memcpy

// DXGI format for 32-bit float RGBA
#ifndef DXGI_FORMAT_R32G32B32A32_FLOAT
#define DXGI_FORMAT_R32G32B32A32_FLOAT 2
#endif

SpoutBridge::SpoutBridge()
{
}

SpoutBridge::~SpoutBridge()
{
    shutdown();
}

bool SpoutBridge::initialize(int width, int height,
                              const std::string& senderName,
                              const std::string& receiverName)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    
    try
    {
        // Enable Spout's built-in logging to see internal errors
        static bool spoutLogEnabled = false;
        if (!spoutLogEnabled)
        {
            try
            {
                spoututils::EnableSpoutLogFile("SpoutBridge.log");
                spoututils::SetSpoutLogLevel(spoututils::SPOUT_LOG_VERBOSE);
                spoutLogEnabled = true;
                LOG_INFO(SPOUT, "Enabled Spout internal logging to SpoutBridge.log");
            }
            catch (...)
            {
                LOG_WARNING(SPOUT, "Failed to enable Spout logging (non-fatal)");
            }
        }
        
        LOG_INFO(SPOUT, "SpoutBridge::initialize (SpoutDX) called: " + std::to_string(width) + "x" + std::to_string(height));
        
        // Shutdown any existing connections safely
        if (m_spoutSender)
        {
            try
            {
                m_spoutSender->ReleaseSender();
                m_spoutSender->CloseDirectX11();
            }
            catch (...) {}
            m_spoutSender.reset();
            LOG_DEBUG(SPOUT, "Released existing sender");
        }
        if (m_spoutReceiver)
        {
            try
            {
                m_spoutReceiver->ReleaseReceiver();
                m_spoutReceiver->CloseDirectX11();
            }
            catch (...) {}
            m_spoutReceiver.reset();
            LOG_DEBUG(SPOUT, "Released existing receiver");
        }
        
        m_senderActive = false;
        m_senderCreated = false;
        m_receiverActive = false;
        m_lastSendResult = false;
        m_sendAttempts = 0;
        m_sendSuccesses = 0;
        
        // Store configuration
        m_width = width;
        m_height = height;
        m_senderName = senderName;
        m_receiverName = receiverName;
        
        // Allocate float buffers (RGBA format, 4 floats per pixel)
        size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
        m_sendBuffer.resize(pixelCount);
        m_receiveBuffer.resize(pixelCount);
        
        // Byte buffer for receiving (we'll convert from whatever format the sender uses)
        m_receiveByteBuffer.resize(pixelCount * sizeof(float));  // Same size as float buffer in bytes
        
        LOG_DEBUG(SPOUT, "Allocated buffers: " + std::to_string(pixelCount * sizeof(float)) + " bytes each");
        
        // Create SpoutDX sender
        m_spoutSender = std::make_unique<spoutDX>();
        if (m_spoutSender)
        {
            // Initialize DirectX 11
            if (m_spoutSender->OpenDirectX11())
            {
                LOG_INFO(SPOUT, "DirectX 11 initialized for sender");
                
                // Set 32-bit float format BEFORE setting sender name
                m_spoutSender->SetSenderFormat(static_cast<DXGI_FORMAT>(DXGI_FORMAT_R32G32B32A32_FLOAT));
                
                // Set sender name
                if (m_spoutSender->SetSenderName(senderName.c_str()))
                {
                    m_senderActive = true;
                    LOG_INFO(SPOUT, "Sender configured: " + senderName + " (R32G32B32A32_FLOAT)");
                }
                else
                {
                    LOG_ERROR(SPOUT, "Failed to set sender name: " + senderName);
                }
            }
            else
            {
                LOG_ERROR(SPOUT, "Failed to initialize DirectX 11 for sender");
            }
        }
        else
        {
            LOG_ERROR(SPOUT, "Failed to create SpoutDX sender object");
        }
        
        // Create SpoutDX receiver
        m_spoutReceiver = std::make_unique<spoutDX>();
        if (m_spoutReceiver)
        {
            if (m_spoutReceiver->OpenDirectX11())
            {
                m_spoutReceiver->SetReceiverName(receiverName.c_str());
                LOG_INFO(SPOUT, "Receiver configured: " + receiverName);
            }
            else
            {
                LOG_WARNING(SPOUT, "Failed to initialize DirectX 11 for receiver");
            }
        }
        
        m_initialized = m_senderActive;
        
        Logger::getInstance().log(Logger::Level::INFO, Logger::Category::SPOUT,
            "SpoutBridge (SpoutDX) initialized", width, 0, 0, 0, 0, 
            m_initialized ? 1 : 0, 0, pixelCount * sizeof(float));
        
        return m_initialized;
    }
    catch (const std::exception& e)
    {
        LOG_ERROR(SPOUT, std::string("Exception during SpoutBridge init: ") + e.what());
        m_initialized = false;
        return false;
    }
    catch (...)
    {
        LOG_ERROR(SPOUT, "Unknown exception during SpoutBridge init");
        m_initialized = false;
        return false;
    }
}

void SpoutBridge::shutdown()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    
    try
    {
        LOG_INFO(SHUTDOWN, "SpoutBridge::shutdown - Stats: " + 
                 std::to_string(m_sendSuccesses) + "/" + std::to_string(m_sendAttempts) + " sends succeeded");
        
        if (m_spoutSender)
        {
            try
            {
                m_spoutSender->ReleaseSender();
                m_spoutSender->CloseDirectX11();
            }
            catch (...) {}
            m_spoutSender.reset();
        }
        
        if (m_spoutReceiver)
        {
            try
            {
                m_spoutReceiver->ReleaseReceiver();
                m_spoutReceiver->CloseDirectX11();
            }
            catch (...) {}
            m_spoutReceiver.reset();
        }
    }
    catch (...) {}
    
    m_initialized = false;
    m_senderActive = false;
    m_senderCreated = false;
    m_receiverActive = false;
}

std::string SpoutBridge::getStatusString() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    
    if (!m_initialized)
        return "Spout: Not initialized";
    
    std::string status = "SpoutDX: ";
    status += std::to_string(m_width) + "x" + std::to_string(m_height) + " 32-bit float\n";
    
    // Sender status
    if (m_senderCreated && m_lastSendResult)
        status += "Out: " + m_senderName + " [ACTIVE]\n";
    else if (m_senderCreated)
        status += "Out: " + m_senderName + " [SEND FAILED]\n";
    else if (m_senderActive)
        status += "Out: " + m_senderName + " [READY]\n";
    else
        status += "Out: " + m_senderName + " [NOT READY]\n";
    
    status += "In: " + m_receiverName + (m_receiverActive ? " [RECEIVING]" : " [Waiting]");
    status += "\nSends: " + std::to_string(m_sendSuccesses) + "/" + std::to_string(m_sendAttempts);
    
    return status;
}

bool SpoutBridge::sendFrame(const SpectralFrame& frame)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    
    m_sendAttempts++;
    
    try
    {
        if (!m_spoutSender || !m_senderActive)
        {
            if (m_sendAttempts <= 5 || m_sendAttempts % 100 == 0)
            {
                LOG_WARNING(SPOUT, "sendFrame: sender not ready");
            }
            m_lastSendResult = false;
            return false;
        }
        
        if (frame.width != m_width || frame.height != m_height)
        {
            LOG_WARNING(SPOUT, "sendFrame: size mismatch - frame:" + 
                       std::to_string(frame.width) + "x" + std::to_string(frame.height) +
                       " expected:" + std::to_string(m_width) + "x" + std::to_string(m_height));
            m_lastSendResult = false;
            return false;
        }
        
        if (frame.pixels.size() != m_sendBuffer.size())
        {
            LOG_ERROR(SPOUT, "sendFrame: pixel buffer size mismatch - frame:" + 
                     std::to_string(frame.pixels.size()) + " buffer:" + std::to_string(m_sendBuffer.size()));
            m_lastSendResult = false;
            return false;
        }
        
        // Copy frame float pixels to send buffer
        std::copy(frame.pixels.begin(), frame.pixels.end(), m_sendBuffer.begin());
        
        // SendImage with float format
        // Row pitch for R32G32B32A32_FLOAT is width * 4 floats * 4 bytes = width * 16 bytes
        unsigned int rowPitch = static_cast<unsigned int>(m_width * 4 * sizeof(float));
        
        bool result = m_spoutSender->SendImage(
            reinterpret_cast<const unsigned char*>(m_sendBuffer.data()),
            static_cast<unsigned int>(m_width),
            static_cast<unsigned int>(m_height),
            rowPitch);
        
        if (result)
        {
            m_sendSuccesses++;
            if (!m_senderCreated)
            {
                m_senderCreated = true;
                LOG_INFO(SPOUT, "First successful SendImage - sender now visible in Spout");
            }
        }
        else
        {
            // Log failures sparingly
            if (m_sendSuccesses == 0 && m_sendAttempts <= 5)
            {
                LOG_WARNING(SPOUT, "SendImage failed (attempt " + std::to_string(m_sendAttempts) + ")");
            }
            else if ((m_sendAttempts - m_sendSuccesses) % 100 == 1)
            {
                LOG_WARNING(SPOUT, "SendImage failed (attempt " + std::to_string(m_sendAttempts) + 
                           ", successes=" + std::to_string(m_sendSuccesses) + ")");
            }
        }
        
        m_lastSendResult = result;
        return result;
    }
    catch (...)
    {
        m_lastSendResult = false;
        return false;
    }
}

bool SpoutBridge::receiveFrame(SpectralFrame& frame)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    
    try
    {
        if (!m_spoutReceiver)
            return false;
        
        // Log receiver status periodically
        static int receiveAttempts = 0;
        receiveAttempts++;
        
        // Use ReceiveTexture() to preserve 32-bit float format
        // ReceiveImage() with byte buffer forces 8-bit conversion - we don't want that
        bool receiveResult = m_spoutReceiver->ReceiveTexture();
        
        // Check if sender size changed (IsUpdated returns true when sender dimensions change)
        if (m_spoutReceiver->IsUpdated())
        {
            unsigned int newWidth = m_spoutReceiver->GetSenderWidth();
            unsigned int newHeight = m_spoutReceiver->GetSenderHeight();
            DXGI_FORMAT senderFormat = m_spoutReceiver->GetSenderFormat();
            LOG_INFO(SPOUT, "Sender updated - size: " + std::to_string(newWidth) + "x" + std::to_string(newHeight) +
                     " format: " + std::to_string(senderFormat) + " (2=RGBA32F)");
            
            // Size mismatch - we can't use this frame
            if (newWidth != static_cast<unsigned int>(m_width) || 
                newHeight != static_cast<unsigned int>(m_height))
            {
                if (receiveAttempts <= 5 || receiveAttempts % 100 == 0)
                {
                    LOG_WARNING(SPOUT, "Sender size mismatch: " + std::to_string(newWidth) + "x" + std::to_string(newHeight) +
                               " (expected " + std::to_string(m_width) + "x" + std::to_string(m_height) + ")");
                }
                return false;
            }
        }
        
        bool isConnected = m_spoutReceiver->IsConnected();
        
        if (receiveAttempts <= 5 || receiveAttempts % 500 == 0)
        {
            LOG_DEBUG(SPOUT, "Receive attempt #" + std::to_string(receiveAttempts) + 
                     " - result:" + std::to_string(receiveResult) +
                     " connected:" + std::to_string(isConnected));
        }
        
        if (receiveResult && isConnected)
        {
            // Get the received texture (in its native format - should be 32-bit float)
            ID3D11Texture2D* receivedTexture = m_spoutReceiver->GetSenderTexture();
            if (!receivedTexture)
            {
                LOG_WARNING(SPOUT, "ReceiveTexture succeeded but GetSenderTexture returned null");
                return false;
            }
            
            // Get device and context for mapping
            ID3D11Device* device = m_spoutReceiver->GetDX11Device();
            ID3D11DeviceContext* context = m_spoutReceiver->GetDX11Context();
            if (!device || !context)
            {
                LOG_WARNING(SPOUT, "Failed to get DX11 device/context");
                return false;
            }
            
            // Log format info on first successful receive
            static bool loggedFormat = false;
            if (!loggedFormat)
            {
                DXGI_FORMAT senderFormat = m_spoutReceiver->GetSenderFormat();
                LOG_INFO(SPOUT, "Receiving texture format: " + std::to_string(senderFormat) + 
                         " (2=RGBA32F, 87=BGRA8). Using texture-based receive for 32-bit float.");
                loggedFormat = true;
            }
            
            // Create a staging texture to read the data from GPU
            D3D11_TEXTURE2D_DESC desc;
            receivedTexture->GetDesc(&desc);
            
            D3D11_TEXTURE2D_DESC stagingDesc = {};
            stagingDesc.Width = desc.Width;
            stagingDesc.Height = desc.Height;
            stagingDesc.MipLevels = 1;
            stagingDesc.ArraySize = 1;
            stagingDesc.Format = desc.Format;  // Preserve the format (should be DXGI_FORMAT_R32G32B32A32_FLOAT)
            stagingDesc.SampleDesc.Count = 1;
            stagingDesc.SampleDesc.Quality = 0;
            stagingDesc.Usage = D3D11_USAGE_STAGING;
            stagingDesc.BindFlags = 0;
            stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            stagingDesc.MiscFlags = 0;
            
            ID3D11Texture2D* stagingTexture = nullptr;
            HRESULT hr = device->CreateTexture2D(&stagingDesc, nullptr, &stagingTexture);
            if (FAILED(hr) || !stagingTexture)
            {
                LOG_WARNING(SPOUT, "Failed to create staging texture, hr=" + std::to_string(hr));
                return false;
            }
            
            // Copy received texture to staging texture
            context->CopyResource(stagingTexture, receivedTexture);
            
            // Map the staging texture to read pixel data
            D3D11_MAPPED_SUBRESOURCE mapped;
            hr = context->Map(stagingTexture, 0, D3D11_MAP_READ, 0, &mapped);
            if (FAILED(hr))
            {
                LOG_WARNING(SPOUT, "Failed to map staging texture, hr=" + std::to_string(hr));
                stagingTexture->Release();
                return false;
            }
            
            // Copy float data from mapped texture
            // Format is R32G32B32A32_FLOAT = 16 bytes per pixel
            size_t pixelCount = static_cast<size_t>(m_width) * m_height;
            const size_t bytesPerPixel = 16;  // 4 floats * 4 bytes
            const size_t rowPitch = mapped.RowPitch;
            
            for (int y = 0; y < m_height; ++y)
            {
                const float* srcRow = reinterpret_cast<const float*>(
                    static_cast<const uint8_t*>(mapped.pData) + y * rowPitch);
                float* dstRow = m_receiveBuffer.data() + y * m_width * 4;
                
                // Copy the row (4 floats per pixel: R, G, B, A)
                std::memcpy(dstRow, srcRow, m_width * bytesPerPixel);
            }
            
            // Unmap and release staging texture
            context->Unmap(stagingTexture, 0);
            stagingTexture->Release();
            
            // Copy to output frame
            frame.resize(m_width, m_height);
            std::copy(m_receiveBuffer.begin(), m_receiveBuffer.end(), frame.pixels.begin());
            
            if (!m_receiverActive)
            {
                m_receiverActive = true;
                LOG_INFO(SPOUT, "Receiver now active - receiving 32-bit float from " + 
                         std::string(m_spoutReceiver->GetSenderName()));
            }
            return true;
        }
        
        // Not receiving
        bool wasActive = m_receiverActive;
        m_receiverActive = isConnected;
        
        if (wasActive && !m_receiverActive)
        {
            LOG_WARNING(SPOUT, "Receiver lost connection");
        }
        
        return false;
    }
    catch (...)
    {
        return false;
    }
}
