//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#include "Logger.h"

#include <iomanip>
#include <iostream>
#include <sstream>

namespace {
    constexpr const char* reset = "\033[0m";
    constexpr const char* muted = "\033[2m";
    constexpr const char* blue = "\033[34m";
    constexpr const char* green = "\033[32m";
    constexpr const char* yellow = "\033[33m";
    constexpr const char* red = "\033[31m";
    constexpr const char* magenta = "\033[35m";
    constexpr const char* cyan = "\033[36m";
}

std::string liveserver::Logger::timestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);

    std::tm local{};
    localtime_r(&time, &local);

    std::ostringstream out;
    out << std::put_time(&local, "%H:%M:%S");
    return out.str();
}

std::string liveserver::Logger::colorFor(const LogLevel level) {
    if (!colors)
        return "";

    switch (level) {
        case LogLevel::Info:
            return blue;
        case LogLevel::Success:
            return green;
        case LogLevel::Warn:
            return yellow;
        case LogLevel::Error:
            return red;
        case LogLevel::Request:
            return cyan;
        case LogLevel::Reload:
            return magenta;
    }

    return "";
}

std::string liveserver::Logger::labelFor(const LogLevel level) {
    switch (level) {
        case LogLevel::Info:
            return "info";
        case LogLevel::Success:
            return "success";
        case LogLevel::Warn:
            return "warn";
        case LogLevel::Error:
            return "error";
        case LogLevel::Request:
            return "http";
        case LogLevel::Reload:
            return "reload";
    }

    return "log";
}

void liveserver::Logger::setEnabled(const bool value) {
    enabled = value;
}

void liveserver::Logger::setColors(const bool value) {
    colors = value;
}

void liveserver::Logger::log(const LogLevel level, const std::string& message) {
    if (!enabled)
        return;

    std::lock_guard lock(outputMutex);
    const std::string color = colorFor(level);

    if (colors)
        std::cout << muted << timestamp() << reset << " ";
    else
        std::cout << timestamp() << " ";

    std::cout << color << std::left << std::setw(7) << labelFor(level) << (colors ? reset : "") << " " << message << "\n";
}

void liveserver::Logger::info(const std::string& message) {
    log(LogLevel::Info, message);
}

void liveserver::Logger::success(const std::string& message) {
    log(LogLevel::Success, message);
}

void liveserver::Logger::warn(const std::string& message) {
    log(LogLevel::Warn, message);
}

void liveserver::Logger::error(const std::string& message) {
    log(LogLevel::Error, message);
}

void liveserver::Logger::reload(const std::string& message) {
    log(LogLevel::Reload, message);
}

void liveserver::Logger::request(const std::string& method, const std::string& path, const int status, const long long durationMs) {
    std::ostringstream out;
    out << method << " " << path << " -> " << status << " " << durationMs << "ms";
    log(LogLevel::Request, out.str());
}
