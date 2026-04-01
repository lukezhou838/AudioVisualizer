#pragma once

#include "Types.h"
#include <string>
#include <fstream>

namespace avrt {

class ConfigManager {
public:
    // Load/save configuration
    static bool loadConfig(const std::string& filename, ProcessingSettings& settings);
    static bool saveConfig(const std::string& filename, const ProcessingSettings& settings);
    
    // Parse command line arguments
    static bool parseCommandLine(int argc, char* argv[], ProcessingSettings& settings,
                                  int& inputDevice, int& outputDevice,
                                  std::string& sendName, std::string& receiveName);
    
    // Print usage
    static void printUsage(const char* programName);
    
    // Print device list
    static void printDevices();
    
    // Print Spout senders
    static void printSpoutSenders();
};

} // namespace avrt
