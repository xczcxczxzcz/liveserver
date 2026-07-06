#include <liveserver/Logger.h>
#include <liveserver/Server.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>

namespace fs = std::filesystem;

struct CliOptions {
    fs::path root = fs::current_path();
    int port = 3000;
    bool autoPort = true;
    bool logging = true;
    bool verbose = false;
    bool colors = true;
    bool liveReload = true;
    int pollMs = 250;
};

struct FileState {
    fs::file_time_type modifiedAt;
    uintmax_t size = 0;
};

void printHelp() {
    std::cout
        << "Usage: liveserver [directory] [options]\n\n"
        << "Options:\n"
        << "  --port <port>          Preferred port (default: 3000)\n"
        << "  --strict-port          Fail if --port is unavailable\n"
        << "  --disable-logging      Disable console logging\n"
        << "  --verbose              Show low-level connection logs\n"
        << "  --no-color             Disable ANSI colors\n"
        << "  --no-live-reload       Disable file watching and browser refresh\n"
        << "  --poll <ms>            File watch poll interval (default: 250)\n"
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

CliOptions parseArgs(const int argc, char** argv) {
    CliOptions options;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];

        if (arg == "--help" || arg == "-h") {
            printHelp();
            std::exit(0);
        }

        if (arg == "--port" || arg == "-p") {
            if (i + 1 >= argc)
                throw std::runtime_error("--port requires a value");
            options.port = parseInt(argv[++i], "--port");
            if (options.port <= 0 || options.port > 65535)
                throw std::runtime_error("--port must be between 1 and 65535");
            continue;
        }

        if (arg == "--strict-port") {
            options.autoPort = false;
            continue;
        }

        if (arg == "--disable-logging" || arg == "--quiet") {
            options.logging = false;
            continue;
        }

        if (arg == "--verbose") {
            options.verbose = true;
            continue;
        }

        if (arg == "--no-color") {
            options.colors = false;
            continue;
        }

        if (arg == "--no-live-reload") {
            options.liveReload = false;
            continue;
        }

        if (arg == "--poll") {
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

std::unordered_map<std::string, FileState> snapshotFiles(const fs::path& root) {
    std::unordered_map<std::string, FileState> snapshot;

    for (const auto& entry : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied)) {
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
        changedPath = "file tree";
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
    CliOptions cli;
    try {
        cli = parseArgs(argc, argv);
    } catch (const std::exception& e) {
        liveserver::Logger::error(e.what());
        printHelp();
        return 1;
    }

    liveserver::Logger::setEnabled(cli.logging);
    liveserver::Logger::setColors(cli.colors);

    liveserver::Config config;
    config.port = cli.port;
    config.autoSelectPort = cli.autoPort;
    config.requestLogging = cli.logging;
    config.verboseLogging = cli.verbose;
    config.liveReload = cli.liveReload;
    config.sendExceptions = true;

    liveserver::Server server{config};
    server.addStaticDirectory(cli.root);

    std::mutex clientsMutex;
    std::set<liveserver::WebSocket*> clients;
    std::atomic<bool> running{true};

    if (cli.liveReload) {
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
    if (cli.liveReload) {
        watcher = std::thread([&]() {
            auto previous = snapshotFiles(cli.root);
            liveserver::Logger::info("Watching " + cli.root.string());

            while (running.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(cli.pollMs));

                std::string changedPath;
                auto current = snapshotFiles(cli.root);
                if (!hasChanged(previous, current, changedPath)) {
                    previous = std::move(current);
                    continue;
                }

                previous = std::move(current);
                liveserver::Logger::reload("Change detected: " + changedPath);

                std::lock_guard lock(clientsMutex);
                for (liveserver::WebSocket* client : clients) {
                    if (client && client->isOpen())
                        client->sendText("reload");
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
