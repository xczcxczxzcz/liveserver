//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#ifndef LIVESERVER_LOGGER_H
#define LIVESERVER_LOGGER_H

#include <chrono>
#include <mutex>
#include <string>

namespace liveserver {
    enum class LogLevel {
        Info,
        Success,
        Warn,
        Error,
        Request,
        Reload
    };

    class Logger {
    private:
        static inline bool enabled = true;
        static inline bool colors = true;
        static inline std::mutex outputMutex;

        static std::string timestamp();
        static std::string colorFor(LogLevel level);
        static std::string labelFor(LogLevel level);

    public:
        static void setEnabled(bool value);
        static void setColors(bool value);

        static void log(LogLevel level, const std::string& message);
        static void info(const std::string& message);
        static void success(const std::string& message);
        static void warn(const std::string& message);
        static void error(const std::string& message);
        static void reload(const std::string& message);
        static void request(const std::string& method, const std::string& path, int status, long long durationMs);
    };
}

#endif //LIVESERVER_LOGGER_H
