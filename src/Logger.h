#pragma once

#include <string>
#include <fstream>
#include <mutex>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <filesystem>

/**
 * CSV Logger for Audio Visualizer VST
 * Logs to: %APPDATA%/AudioVisualizerVST/log_YYYYMMDD_HHMMSS.csv
 * 
 * Columns:
 * timestamp, level, category, message, imageSize, hopSize, sampleRate, 
 * frameCount, processingTimeMs, spoutSendOk, spoutReceiveOk, pixelBufferSize
 */
class Logger
{
public:
    enum class Level { DEBUG, INFO, WARNING, ERROR };
    enum class Category { INIT, PARAM, AUDIO, SPOUT, PERF, SHUTDOWN };
    
    static Logger& getInstance()
    {
        static Logger instance;
        return instance;
    }
    
    void initialize()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        
        if (m_initialized)
            return;
        
        // Create log directory in AppData
        std::filesystem::path appDataPath;
        char* appData = nullptr;
        size_t len = 0;
        if (_dupenv_s(&appData, &len, "APPDATA") == 0 && appData != nullptr)
        {
            appDataPath = appData;
            free(appData);
        }
        else
        {
            appDataPath = std::filesystem::temp_directory_path();
        }
        
        m_logDir = appDataPath / "AudioVisualizerVST";
        std::filesystem::create_directories(m_logDir);
        
        // Generate timestamped filename
        auto now = std::chrono::system_clock::now();
        auto time_t = std::chrono::system_clock::to_time_t(now);
        std::tm tm_buf;
        localtime_s(&tm_buf, &time_t);
        
        std::ostringstream filename;
        filename << "log_" 
                 << std::put_time(&tm_buf, "%Y%m%d_%H%M%S")
                 << ".csv";
        
        m_logPath = m_logDir / filename.str();
        
        // Open file and write header
        m_file.open(m_logPath, std::ios::out | std::ios::trunc);
        if (m_file.is_open())
        {
            m_file << "timestamp,level,category,message,imageSize,hopSize,sampleRate,"
                   << "frameCount,processingTimeUs,spoutSendResult,spoutReceiveResult,"
                   << "pixelBufferSize,fftSize,totalFramesSent,avgProcessingTimeUs\n";
            m_file.flush();
            m_initialized = true;
        }
    }
    
    void shutdown()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_file.is_open())
        {
            m_file.close();
        }
        m_initialized = false;
    }
    
    void log(Level level, Category category, const std::string& message,
             int imageSize = 0, int hopSize = 0, double sampleRate = 0,
             uint64_t frameCount = 0, int64_t processingTimeUs = 0,
             int spoutSendResult = -1, int spoutReceiveResult = -1,
             size_t pixelBufferSize = 0, int fftSize = 0)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        
        if (!m_initialized || !m_file.is_open())
            return;
        
        // Update stats
        if (spoutSendResult == 1) m_totalFramesSent++;
        if (processingTimeUs > 0)
        {
            m_totalProcessingTimeUs += processingTimeUs;
            m_processingTimeSamples++;
        }
        
        // Get timestamp
        auto now = std::chrono::system_clock::now();
        auto time_t = std::chrono::system_clock::to_time_t(now);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch()) % 1000;
        
        std::tm tm_buf;
        localtime_s(&tm_buf, &time_t);
        
        std::ostringstream timestamp;
        timestamp << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S")
                  << "." << std::setfill('0') << std::setw(3) << ms.count();
        
        // Calculate average processing time
        int64_t avgProcessingUs = m_processingTimeSamples > 0 
            ? m_totalProcessingTimeUs / m_processingTimeSamples : 0;
        
        // Write CSV row
        m_file << timestamp.str() << ","
               << levelToString(level) << ","
               << categoryToString(category) << ","
               << escapeCSV(message) << ","
               << imageSize << ","
               << hopSize << ","
               << std::fixed << std::setprecision(1) << sampleRate << ","
               << frameCount << ","
               << processingTimeUs << ","
               << spoutSendResult << ","
               << spoutReceiveResult << ","
               << pixelBufferSize << ","
               << fftSize << ","
               << m_totalFramesSent << ","
               << avgProcessingUs << "\n";
        
        m_file.flush();
    }
    
    // Convenience methods
    void info(Category cat, const std::string& msg) { log(Level::INFO, cat, msg); }
    void warning(Category cat, const std::string& msg) { log(Level::WARNING, cat, msg); }
    void error(Category cat, const std::string& msg) { log(Level::ERROR, cat, msg); }
    void debug(Category cat, const std::string& msg) { log(Level::DEBUG, cat, msg); }
    
    std::string getLogPath() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_logPath.string();
    }
    
    uint64_t getTotalFramesSent() const { return m_totalFramesSent; }
    int64_t getAvgProcessingTimeUs() const 
    { 
        return m_processingTimeSamples > 0 
            ? m_totalProcessingTimeUs / m_processingTimeSamples : 0; 
    }
    
private:
    Logger() = default;
    ~Logger() { shutdown(); }
    
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    
    static const char* levelToString(Level level)
    {
        switch (level)
        {
            case Level::DEBUG:   return "DEBUG";
            case Level::INFO:    return "INFO";
            case Level::WARNING: return "WARNING";
            case Level::ERROR:   return "ERROR";
            default:             return "UNKNOWN";
        }
    }
    
    static const char* categoryToString(Category cat)
    {
        switch (cat)
        {
            case Category::INIT:     return "INIT";
            case Category::PARAM:    return "PARAM";
            case Category::AUDIO:    return "AUDIO";
            case Category::SPOUT:    return "SPOUT";
            case Category::PERF:     return "PERF";
            case Category::SHUTDOWN: return "SHUTDOWN";
            default:                 return "UNKNOWN";
        }
    }
    
    static std::string escapeCSV(const std::string& str)
    {
        std::string result;
        result.reserve(str.size() + 2);
        bool needsQuotes = false;
        
        for (char c : str)
        {
            if (c == '"')
            {
                result += "\"\"";
                needsQuotes = true;
            }
            else if (c == ',' || c == '\n' || c == '\r')
            {
                result += c;
                needsQuotes = true;
            }
            else
            {
                result += c;
            }
        }
        
        if (needsQuotes)
            return "\"" + result + "\"";
        return result;
    }
    
    mutable std::mutex m_mutex;
    std::ofstream m_file;
    std::filesystem::path m_logDir;
    std::filesystem::path m_logPath;
    bool m_initialized = false;
    
    // Stats
    uint64_t m_totalFramesSent = 0;
    int64_t m_totalProcessingTimeUs = 0;
    int64_t m_processingTimeSamples = 0;
};

// Convenience macro
#define LOG_INFO(cat, msg) Logger::getInstance().info(Logger::Category::cat, msg)
#define LOG_WARNING(cat, msg) Logger::getInstance().warning(Logger::Category::cat, msg)
#define LOG_ERROR(cat, msg) Logger::getInstance().error(Logger::Category::cat, msg)
#define LOG_DEBUG(cat, msg) Logger::getInstance().debug(Logger::Category::cat, msg)
