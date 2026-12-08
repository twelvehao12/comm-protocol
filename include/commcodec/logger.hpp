#pragma once
#include <functional>
#include <string>
#include <utility>

namespace commcodec {
enum class LogLevel { Debug = 0, Info, Warning, Error, Off };

struct LogRecord {
    LogLevel level{LogLevel::Info};
    std::string component;
    std::string message;
};

using LogCallback = std::function<void(const LogRecord&)>;

// Optional logger. An empty callback makes logging a no-op.
class Logger {
public:
    Logger() = default;
    explicit Logger(LogCallback callback, LogLevel threshold = LogLevel::Info)
        : callback_(std::move(callback)), threshold_(threshold) {}

    void setCallback(LogCallback callback) { callback_ = std::move(callback); }
    void setThreshold(LogLevel threshold) { threshold_ = threshold; }
    bool enabled(LogLevel level) const {
        return callback_ && level != LogLevel::Off && threshold_ != LogLevel::Off &&
               static_cast<int>(level) >= static_cast<int>(threshold_);
    }
    void log(LogLevel level, const std::string& component,
             const std::string& message) const {
        if (enabled(level)) {
            try { callback_(LogRecord{level, component, message}); }
            catch (...) { /* Logging must not alter codec behavior. */ }
        }
    }
private:
    LogCallback callback_{};
    LogLevel threshold_{LogLevel::Info};
};
}
