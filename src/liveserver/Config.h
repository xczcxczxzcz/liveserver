//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#ifndef LIVESERVER_CONFIG_H
#define LIVESERVER_CONFIG_H

#include <string>
#include <filesystem>
#include <vector>
namespace fs = std::filesystem;

namespace liveserver {
    struct ServerConfig {
        size_t requestChunkSize = 4069;
        size_t responseChunkSize = 4096;
        size_t maxRequestSize = 8 * 1024 * 1024; // 8MB
        size_t maxWebSocketFrameSize = 1024 * 1024; // 1MB
        size_t maxRequestsPerConnection = 100;
        size_t timeout = 5;
        size_t maxThreads = 16;

        int port = 3000;
        std::string host = "127.0.0.1";
        bool autoSelectPort = true;
        bool liveReload = false;
        std::string liveReloadPath = "/__liveserver";
        bool spaFallback = false;
        bool openBrowser = false;
        bool requestLogging = true;
        bool verboseLogging = false;
        bool sendExceptions = false;
    };

    struct UserConfig {
        fs::path root = fs::current_path();
        int port = 3000;
        std::string host = "127.0.0.1";
        bool autoPort = true;
        bool logging = true;
        bool verbose = false;
        bool colors = true;
        bool liveReload = true;
        bool spaFallback = false;
        bool openBrowser = false;
        int pollMs = 250;
        std::vector<std::string> ignoreGlobs{".git", ".git/**", "node_modules", "node_modules/**"};
    };

    UserConfig loadUserConfigFromFile(const fs::path& path);
}

#endif //LIVESERVER_CONFIG_H
