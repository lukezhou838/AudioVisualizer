#pragma once
// Minimal OpenEXR Reader/Writer for 32-bit float RGBA images
// Supports uncompressed scanline format only

#include <vector>
#include <string>
#include <fstream>
#include <cstring>
#include <cstdint>
#include <stdexcept>
#include <algorithm>

namespace exr {

struct RGBA {
    float r, g, b, a;
    RGBA() : r(0), g(0), b(0), a(0) {}
    RGBA(float r_, float g_, float b_, float a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}
};

struct Image {
    int width;
    int height;
    std::vector<RGBA> pixels;  // Row-major, bottom-to-top
    
    Image() : width(0), height(0) {}
    Image(int w, int h) : width(w), height(h), pixels(w * h) {}
    
    RGBA& at(int x, int y) { return pixels[y * width + x]; }
    const RGBA& at(int x, int y) const { return pixels[y * width + x]; }
    
    void resize(int w, int h) {
        width = w;
        height = h;
        pixels.resize(w * h);
    }
    
    void clear(const RGBA& color = RGBA()) {
        std::fill(pixels.begin(), pixels.end(), color);
    }
};

// Write 32-bit float RGBA EXR file (uncompressed scanline)
inline bool writeEXR(const std::string& filename, const Image& image) {
    std::ofstream file(filename, std::ios::binary);
    if (!file) return false;
    
    // Magic number
    uint32_t magic = 20000630;
    file.write(reinterpret_cast<const char*>(&magic), 4);
    
    // Version (2 = scanline, no tiles)
    uint32_t version = 2;
    file.write(reinterpret_cast<const char*>(&version), 4);
    
    // Helper to write attribute
    auto writeAttr = [&](const char* name, const char* type, const void* data, size_t size) {
        file.write(name, strlen(name) + 1);
        file.write(type, strlen(type) + 1);
        uint32_t sz = static_cast<uint32_t>(size);
        file.write(reinterpret_cast<const char*>(&sz), 4);
        file.write(reinterpret_cast<const char*>(data), size);
    };
    
    // Channels attribute
    {
        file.write("channels", 9);
        file.write("chlist", 7);
        
        // Calculate size: 4 channels (A, B, G, R) each with name + null + 16 bytes + final null
        // Channel entry: name (null-terminated) + pixel type (4) + pLinear (1) + reserved (3) + xSampling (4) + ySampling (4)
        struct ChannelEntry {
            uint32_t pixelType;  // 2 = FLOAT
            uint8_t pLinear;
            uint8_t reserved[3];
            int32_t xSampling;
            int32_t ySampling;
        };
        
        std::vector<char> chlistData;
        const char* channelNames[] = {"A", "B", "G", "R"};  // Alphabetical order
        for (const char* ch : channelNames) {
            size_t nameLen = strlen(ch) + 1;
            chlistData.insert(chlistData.end(), ch, ch + nameLen);
            ChannelEntry entry = {2, 0, {0,0,0}, 1, 1};
            const char* entryBytes = reinterpret_cast<const char*>(&entry);
            chlistData.insert(chlistData.end(), entryBytes, entryBytes + sizeof(entry));
        }
        chlistData.push_back('\0');  // End of channel list
        
        uint32_t chlistSize = static_cast<uint32_t>(chlistData.size());
        file.write(reinterpret_cast<const char*>(&chlistSize), 4);
        file.write(chlistData.data(), chlistData.size());
    }
    
    // Compression (0 = none)
    {
        uint8_t compression = 0;
        writeAttr("compression", "compression", &compression, 1);
    }
    
    // Data window
    {
        int32_t dataWindow[4] = {0, 0, image.width - 1, image.height - 1};
        writeAttr("dataWindow", "box2i", dataWindow, 16);
    }
    
    // Display window
    {
        int32_t displayWindow[4] = {0, 0, image.width - 1, image.height - 1};
        writeAttr("displayWindow", "box2i", displayWindow, 16);
    }
    
    // Line order (0 = increasing Y)
    {
        uint8_t lineOrder = 0;
        writeAttr("lineOrder", "lineOrder", &lineOrder, 1);
    }
    
    // Pixel aspect ratio
    {
        float pixelAspect = 1.0f;
        writeAttr("pixelAspectRatio", "float", &pixelAspect, 4);
    }
    
    // Screen window center
    {
        float center[2] = {0.0f, 0.0f};
        writeAttr("screenWindowCenter", "v2f", center, 8);
    }
    
    // Screen window width
    {
        float screenWidth = 1.0f;
        writeAttr("screenWindowWidth", "float", &screenWidth, 4);
    }
    
    // End of header (NO custom metadata)
    file.put('\0');
    
    // Calculate scanline offsets
    size_t scanlineDataSize = image.width * 4 * sizeof(float);  // 4 channels, 32-bit float
    size_t offsetTablePos = file.tellp();
    
    // Write placeholder offset table
    std::vector<uint64_t> offsets(image.height);
    file.write(reinterpret_cast<const char*>(offsets.data()), offsets.size() * 8);
    
    // Write scanlines (bottom to top in EXR)
    std::vector<float> scanlineBuffer(image.width * 4);
    
    for (int y = 0; y < image.height; ++y) {
        offsets[y] = file.tellp();
        
        // Scanline header: y coordinate (4 bytes) + data size (4 bytes)
        int32_t yCoord = y;
        uint32_t dataSize = static_cast<uint32_t>(scanlineDataSize);
        file.write(reinterpret_cast<const char*>(&yCoord), 4);
        file.write(reinterpret_cast<const char*>(&dataSize), 4);
        
        // Pack channels in alphabetical order (A, B, G, R), each as contiguous block
        std::vector<float> A(image.width), B(image.width), G(image.width), R(image.width);
        for (int x = 0; x < image.width; ++x) {
            const RGBA& px = image.at(x, y);
            A[x] = px.a;
            B[x] = px.b;
            G[x] = px.g;
            R[x] = px.r;
        }
        
        file.write(reinterpret_cast<const char*>(A.data()), A.size() * sizeof(float));
        file.write(reinterpret_cast<const char*>(B.data()), B.size() * sizeof(float));
        file.write(reinterpret_cast<const char*>(G.data()), G.size() * sizeof(float));
        file.write(reinterpret_cast<const char*>(R.data()), R.size() * sizeof(float));
    }
    
    // Go back and write actual offsets
    file.seekp(offsetTablePos);
    file.write(reinterpret_cast<const char*>(offsets.data()), offsets.size() * 8);
    
    return true;
}

// Read 32-bit float RGBA EXR file
inline Image readEXR(const std::string& filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Cannot open file: " + filename);
    }
    
    // Check magic number
    uint32_t magic;
    file.read(reinterpret_cast<char*>(&magic), 4);
    if (magic != 20000630) {
        throw std::runtime_error("Not a valid EXR file");
    }
    
    // Read version
    uint32_t version;
    file.read(reinterpret_cast<char*>(&version), 4);
    
    Image image;
    int dataWindowXMin = 0, dataWindowYMin = 0, dataWindowXMax = 0, dataWindowYMax = 0;
    std::vector<std::string> channelNames;
    
    // Parse header attributes
    while (true) {
        std::string attrName;
        char c;
        while (file.get(c) && c != '\0') {
            attrName += c;
        }
        
        if (attrName.empty()) break;  // End of header
        
        std::string attrType;
        while (file.get(c) && c != '\0') {
            attrType += c;
        }
        
        uint32_t attrSize;
        file.read(reinterpret_cast<char*>(&attrSize), 4);
        
        std::vector<char> attrData(attrSize);
        file.read(attrData.data(), attrSize);
        
        if (attrName == "dataWindow" && attrType == "box2i") {
            const int32_t* box = reinterpret_cast<const int32_t*>(attrData.data());
            dataWindowXMin = box[0];
            dataWindowYMin = box[1];
            dataWindowXMax = box[2];
            dataWindowYMax = box[3];
        }
        else if (attrName == "channels" && attrType == "chlist") {
            // Parse channel list
            const char* ptr = attrData.data();
            const char* end = ptr + attrSize;
            while (ptr < end && *ptr != '\0') {
                std::string chName = ptr;
                ptr += chName.length() + 1 + 16;  // name + null + 16 bytes of channel data
                channelNames.push_back(chName);
            }
        }
        // Ignore all other attributes (no metadata reading)
    }
    
    int width = dataWindowXMax - dataWindowXMin + 1;
    int height = dataWindowYMax - dataWindowYMin + 1;
    image.resize(width, height);
    
    // Read offset table
    std::vector<uint64_t> offsets(height);
    file.read(reinterpret_cast<char*>(offsets.data()), offsets.size() * 8);
    
    // Read scanlines
    for (int y = 0; y < height; ++y) {
        file.seekg(offsets[y]);
        
        int32_t yCoord;
        uint32_t dataSize;
        file.read(reinterpret_cast<char*>(&yCoord), 4);
        file.read(reinterpret_cast<char*>(&dataSize), 4);
        
        // Read channel data (A, B, G, R order)
        std::vector<float> A(width), B(width), G(width), R(width);
        file.read(reinterpret_cast<char*>(A.data()), width * sizeof(float));
        file.read(reinterpret_cast<char*>(B.data()), width * sizeof(float));
        file.read(reinterpret_cast<char*>(G.data()), width * sizeof(float));
        file.read(reinterpret_cast<char*>(R.data()), width * sizeof(float));
        
        for (int x = 0; x < width; ++x) {
            image.at(x, y) = RGBA(R[x], G[x], B[x], A[x]);
        }
    }
    
    return image;
}

} // namespace exr
