//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#ifndef LIVESERVER_SERVER_H
#define LIVESERVER_SERVER_H
#include <functional>
#include <filesystem>
#include <mutex>
#include <unordered_set>

#include "Config.h"
#include "Request.h"
#include "Route.h"
#include "ThreadPool.h"
#include "WebSocket.h"

namespace fs = std::filesystem;

namespace liveserver {
    using NextFunc = std::function<void()>;
    using RouteFunc = std::function<void(Request&, Response&)>;
    using MiddlewareFunc = std::function<void(Request&, Response&, NextFunc)>;
    using WebSocketFunc = std::function<void(WebSocket&)>;

    struct WebSocketRoute {
        std::string path;
        WebSocketFunc handler;
    };

    class Server {
    private:
        std::vector<Route> routes;
        std::vector<WebSocketRoute> webSocketRoutes;
        std::vector<MiddlewareFunc> globalMiddlewares;
        std::vector<fs::path> staticDirectories;
        std::unique_ptr<ThreadPool> threadPool;

        bool started = false;

        int server_fd;
        std::atomic<bool> stopRequested{false};
        std::atomic<bool> stopCompleted{false};
        std::atomic<int> activeConnections{0};
        std::mutex activeWebSocketsMutex;
        std::unordered_set<int> activeWebSockets;

        static std::mutex registryMutex;
        static std::vector<Server*> registry;
        static std::atomic<bool> globalShutdownRequested;

        void handleClient(int client_fd);
        void closeActiveWebSockets();
        void requestLog(int client, const std::string& message) const;

        ServerConfig config;
    public:
        Server(const ServerConfig& config) : server_fd(-1), config(config) {
            std::lock_guard lock(registryMutex);
            registry.push_back(this);
        }
        ~Server() {
            std::lock_guard lock(registryMutex);
            std::erase(registry, this);
        }

        static void shutdownSignalHandler(int signal);

        void addRoute(Method method, const std::string& path, const RouteFunc& handler);
        void addRoute(Method method, const std::string& path, const std::vector<MiddlewareFunc>& middleware, const RouteFunc& handler);
        void addWebSocket(const std::string& path, const WebSocketFunc& handler);

        void addMiddleware(const MiddlewareFunc& middleware);
        void addStaticDirectory(const fs::path& directory);

        [[nodiscard]] ServerConfig getConfig() const { return config; }
        [[nodiscard]] int getPort() const { return config.port; }
        void start();
        void startNonBlocking();

        void shutdown();
        static void requestGlobalShutdown();
    };
}

#endif //LIVESERVER_SERVER_H
