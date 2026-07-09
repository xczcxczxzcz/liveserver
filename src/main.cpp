#include <liveserver/Logger.h>
#include <liveserver/Server.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fnmatch.h>
#include <iostream>
#include <mutex>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
constexpr std::string_view version = "0.1.3";

struct FileState {
    fs::file_time_type modifiedAt;
    uintmax_t size = 0;
};

void printHelp() {
    std::cout
        << "Usage: liveserver [directory] [options]\n\n"
        << "Options:\n"
        << "  --port <port>          Preferred port (default: 3000)\n"
        << "  --host <addr>          Bind host (default: 127.0.0.1)\n"
        << "  --config <path>        The path to load the liveserver config from\n"
        << "  --strict-port          Fail if --port is unavailable\n"
        << "  --open                 Open the served URL in the default browser\n"
        << "  --spa                  Fallback unknown paths to index.html\n"
        << "  --ignore <glob>        Ignore file watcher paths (repeatable)\n"
        << "  --disable-logging      Disable console logging\n"
        << "  --verbose              Show low-level connection logs\n"
        << "  --no-color             Disable ANSI colors\n"
        << "  --no-live-reload       Disable file watching and browser refresh\n"
        << "  --poll <ms>            File watch poll interval (default: 250)\n"
        << "  --version              Show version\n"
        << "  --help                 Show this help\n";
}

int parseInt(const std::string& value, const std::string& option) {
    try {
        size_t consumed = 0;
        const int parsed = std::stoi(value, &consumed);
        if (consumed != value.size())
            throw std::invalid_argument("trailing data");
        return parsed;
    } catch (const std::exception&) {
        throw std::runtime_error("Invalid value for " + option + ": " + value);
    }
}

liveserver::UserConfig parseArgs(const int argc, char** argv, liveserver::UserConfig options)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];

        if (arg == "--help" || arg == "-h")
        {
            printHelp();
            std::exit(0);
        }

        if (arg == "--config")
        {
            if (i + 1 >= argc)
                throw std::runtime_error("--config requires a value");

            ++i;
            continue;
        }

        if (arg == "--port" || arg == "-p")
        {
            if (i + 1 >= argc)
                throw std::runtime_error("--port requires a value");

            options.port = parseInt(argv[++i], "--port");

            if (options.port <= 0 || options.port > 65535)
                throw std::runtime_error("--port must be between 1 and 65535");

            continue;
        }

        if (arg == "--host")
        {
            if (i + 1 >= argc)
                throw std::runtime_error("--host requires a value");

            options.host = argv[++i];
            continue;
        }

        if (arg == "--strict-port")
        {
            options.autoPort = false;
            continue;
        }

        if (arg == "--open")
        {
            options.openBrowser = true;
            continue;
        }

        if (arg == "--spa")
        {
            options.spaFallback = true;
            continue;
        }

        if (arg == "--ignore")
        {
            if (i + 1 >= argc)
                throw std::runtime_error("--ignore requires a value");

            options.ignoreGlobs.emplace_back(argv[++i]);
            continue;
        }

        if (arg == "--version" || arg == "-v")
        {
            std::cout << "liveserver " << version << "\n";
            std::exit(0);
        }

        if (arg == "--disable-logging" || arg == "--quiet")
        {
            options.logging = false;
            continue;
        }

        if (arg == "--verbose")
        {
            options.verbose = true;
            continue;
        }

        if (arg == "--no-color")
        {
            options.colors = false;
            continue;
        }

        if (arg == "--no-live-reload")
        {
            options.liveReload = false;
            continue;
        }

        if (arg == "--poll")
        {
            if (i + 1 >= argc)
                throw std::runtime_error("--poll requires a value");

            options.pollMs = parseInt(argv[++i], "--poll");

            if (options.pollMs < 50)
                throw std::runtime_error("--poll must be bigger than 50ms");

            continue;
        }

        if (!arg.empty() && arg[0] == '-')
            throw std::runtime_error("Unknown option: " + arg);

        options.root = arg;
    }

    options.root = fs::weakly_canonical(options.root);

    if (!fs::exists(options.root) || !fs::is_directory(options.root))
        throw std::runtime_error("Directory does not exist: " + options.root.string());

    return options;
}

std::optional<fs::path> findConfigPath(const int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg != "--config")
            continue;

        if (i + 1 >= argc)
            throw std::runtime_error("--config requires a value");

        return argv[i + 1];
    }

    return std::nullopt;
}

liveserver::UserConfig loadConfigLayer(const std::optional<fs::path>& configPath)
{
    if (configPath)
    {
        if (!fs::exists(*configPath))
            throw std::runtime_error("Config file does not exist: " + configPath->string());

        return liveserver::loadUserConfigFromFile(*configPath);
    }

    const fs::path defaultPath = "liveserver.json";
    if (!fs::exists(defaultPath))
        return {};

    return liveserver::loadUserConfigFromFile(defaultPath);
}

std::string normalizePathForGlob(std::string path) {
    for (char& c : path) {
        if (c == '\\')
            c = '/';
    }
    return path;
}

bool isIgnoredPath(const fs::path& root, const fs::path& path, const std::vector<std::string>& globs) {
    std::error_code ec;
    std::string relative = fs::relative(path, root, ec).string();
    if (ec)
        relative = path.filename().string();

    relative = normalizePathForGlob(relative);
    const std::string filename = path.filename().string();

    for (const std::string& glob : globs) {
        const std::string normalizedGlob = normalizePathForGlob(glob);
        if (fnmatch(normalizedGlob.c_str(), relative.c_str(), FNM_PATHNAME) == 0)
            return true;

        if (fnmatch(normalizedGlob.c_str(), filename.c_str(), 0) == 0)
            return true;
    }

    return false;
}

std::string requestPathForFile(const fs::path& root, const fs::path& path) {
    std::error_code ec;
    const fs::path relative = fs::relative(path, root, ec);
    if (ec)
        return "/" + path.filename().string();

    return "/" + normalizePathForGlob(relative.string());
}

std::string jsonEscape(const std::string& value) {
    std::string escaped;
    escaped.reserve(value.size());

    for (const char c : value) {
        switch (c) {
            case '\\': escaped += "\\\\"; break;
            case '"': escaped += "\\\""; break;
            case '\b': escaped += "\\b"; break;
            case '\f': escaped += "\\f"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default: escaped.push_back(c); break;
        }
    }

    return escaped;
}

std::unordered_map<std::string, FileState> snapshotFiles(const fs::path& root, const std::vector<std::string>& ignoreGlobs) {
    std::unordered_map<std::string, FileState> snapshot;

    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied);
    const fs::recursive_directory_iterator end;
    for (; it != end; ++it) {
        const auto& entry = *it;
        if (isIgnoredPath(root, entry.path(), ignoreGlobs)) {
            if (entry.is_directory())
                it.disable_recursion_pending();
            continue;
        }

        if (!entry.is_regular_file())
            continue;

        std::error_code ec;
        const fs::path& path = entry.path();
        const auto modifiedAt = fs::last_write_time(path, ec);
        if (ec)
            continue;

        const uintmax_t size = fs::file_size(path, ec);
        if (ec)
            continue;

        snapshot[path.string()] = FileState{modifiedAt, size};
    }

    return snapshot;
}

bool hasChanged(
    const std::unordered_map<std::string, FileState>& before,
    const std::unordered_map<std::string, FileState>& after,
    std::string& changedPath
) {
    if (before.size() != after.size()) {
        for (const auto& entry : after) {
            const auto& path = entry.first;
            if (!before.contains(path)) {
                changedPath = path;
                return true;
            }
        }

        for (const auto& entry : before) {
            const auto& path = entry.first;
            if (!after.contains(path)) {
                changedPath = path;
                return true;
            }
        }

        changedPath = "";
        return true;
    }

    for (const auto& [path, state] : after) {
        const auto it = before.find(path);
        if (it == before.end() || it->second.modifiedAt != state.modifiedAt || it->second.size != state.size) {
            changedPath = path;
            return true;
        }
    }

    return false;
}

int main(const int argc, char** argv) {
    liveserver::UserConfig userConfig;
    try {
        const auto configPath = findConfigPath(argc, argv);

        userConfig = loadConfigLayer(configPath);
        userConfig = parseArgs(argc, argv, userConfig);
    }
    catch (const std::exception& e) {
        liveserver::Logger::error(e.what());
        printHelp();
        return 1;
    }

    liveserver::Logger::setEnabled(userConfig.logging);
    liveserver::Logger::setColors(userConfig.colors);

    liveserver::ServerConfig config;
    config.port = userConfig.port;
    config.host = userConfig.host;
    config.autoSelectPort = userConfig.autoPort;
    config.requestLogging = userConfig.logging;
    config.verboseLogging = userConfig.verbose;
    config.liveReload = userConfig.liveReload;
    config.spaFallback = userConfig.spaFallback;
    config.openBrowser = userConfig.openBrowser;
    config.sendExceptions = true;

    liveserver::Server server{config};
    server.addStaticDirectory(userConfig.root);

    std::mutex clientsMutex;
    std::set<liveserver::WebSocket*> clients;
    std::atomic running{true};

    if (userConfig.liveReload) {
        server.addWebSocket(config.liveReloadPath, [&](liveserver::WebSocket& socket) {
            {
                std::lock_guard lock(clientsMutex);
                clients.insert(&socket);
            }

            while (socket.isOpen()) {
                const auto message = socket.receive();
                if (!message)
                    break;
            }

            std::lock_guard lock(clientsMutex);
            clients.erase(&socket);
        });
    }

    std::thread watcher;
    if (userConfig.liveReload) {
        watcher = std::thread([&]() {
            auto previous = snapshotFiles(userConfig.root, userConfig.ignoreGlobs);
            liveserver::Logger::info("Watching " + userConfig.root.string());

            while (running.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(userConfig.pollMs));

                std::string changedPath;
                auto current = snapshotFiles(userConfig.root, userConfig.ignoreGlobs);
                if (!hasChanged(previous, current, changedPath)) {
                    previous = std::move(current);
                    continue;
                }

                previous = std::move(current);
                const std::string requestPath = changedPath.empty() ? "" : requestPathForFile(userConfig.root, changedPath);
                const std::string message = R"({"type":"change","path":")" + jsonEscape(requestPath) + "\"}";
                liveserver::Logger::reload("Change detected: " + (requestPath.empty() ? "file tree" : requestPath));

                std::lock_guard lock(clientsMutex);
                for (liveserver::WebSocket* client : clients) {
                    if (client && client->isOpen())
                        client->sendText(message);
                }
            }
        });
    }

    server.start();
    running.store(false);
    if (watcher.joinable())
        watcher.join();

    return 0;
}
