//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#include "Server.h"

#include <array>
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <optional>
#include <set>
#include <string_view>
#include <thread>
#include <vector>

#include "DirectoryListing.h"
#include "Helpers.h"
#include "LiveReloadClient.h"
#include "Logger.h"
#include "Request.h"

#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

std::mutex liveserver::Server::registryMutex;
std::vector<liveserver::Server*> liveserver::Server::registry;
std::atomic<bool> liveserver::Server::globalShutdownRequested{false};
std::once_flag signalHandlerOnce;

static void registerSignalHandlers() {
    std::signal(SIGINT,  liveserver::Server::shutdownSignalHandler);
    std::signal(SIGTERM, liveserver::Server::shutdownSignalHandler);
    std::signal(SIGQUIT, liveserver::Server::shutdownSignalHandler);
    std::signal(SIGHUP,  liveserver::Server::shutdownSignalHandler);
}

liveserver::Route* findRoute(std::vector<liveserver::Route>& routes, const liveserver::Method method, const std::string& path) {
    for (auto& route : routes) {
        if (route.getMethod() != method) continue;

        std::unordered_map<std::string, std::string> params;
        if (liveserver::Helpers::matchRoute(route.getPath(), path, params))
            return &route;
    }
    return nullptr;
}

liveserver::WebSocketRoute* findWebSocketRoute(std::vector<liveserver::WebSocketRoute>& routes, const std::string& path) {
    for (auto& route : routes) {
        std::unordered_map<std::string, std::string> params;
        if (liveserver::Helpers::matchRoute(route.path, path, params))
            return &route;
    }
    return nullptr;
}

static bool sendAll(int fd, const std::string& data) {
    size_t total = 0;
    while (total < data.size()) {
        const int sent = send(fd, data.c_str() + total, data.size() - total, 0);
        if (sent <= 0) return false;
        total += sent;
    }
    return true;
}

static uint32_t rotateLeft(const uint32_t value, const uint32_t bits) {
    return (value << bits) | (value >> (32 - bits));
}

static std::array<uint8_t, 20> sha1(const std::string& input) {
    std::vector<uint8_t> data(input.begin(), input.end());
    const uint64_t bitLength = static_cast<uint64_t>(data.size()) * 8;

    data.push_back(0x80);
    while ((data.size() % 64) != 56)
        data.push_back(0);

    for (int shift = 56; shift >= 0; shift -= 8)
        data.push_back(static_cast<uint8_t>((bitLength >> shift) & 0xff));

    uint32_t h0 = 0x67452301;
    uint32_t h1 = 0xefcdab89;
    uint32_t h2 = 0x98badcfe;
    uint32_t h3 = 0x10325476;
    uint32_t h4 = 0xc3d2e1f0;

    for (size_t chunk = 0; chunk < data.size(); chunk += 64) {
        uint32_t words[80]{};
        for (int i = 0; i < 16; ++i) {
            const size_t offset = chunk + i * 4;
            words[i] = (static_cast<uint32_t>(data[offset]) << 24)
                | (static_cast<uint32_t>(data[offset + 1]) << 16)
                | (static_cast<uint32_t>(data[offset + 2]) << 8)
                | static_cast<uint32_t>(data[offset + 3]);
        }

        for (int i = 16; i < 80; ++i)
            words[i] = rotateLeft(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);

        uint32_t a = h0;
        uint32_t b = h1;
        uint32_t c = h2;
        uint32_t d = h3;
        uint32_t e = h4;

        for (int i = 0; i < 80; ++i) {
            uint32_t f = 0;
            uint32_t k = 0;

            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5a827999;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ed9eba1;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8f1bbcdc;
            } else {
                f = b ^ c ^ d;
                k = 0xca62c1d6;
            }

            const uint32_t temp = rotateLeft(a, 5) + f + e + k + words[i];
            e = d;
            d = c;
            c = rotateLeft(b, 30);
            b = a;
            a = temp;
        }

        h0 += a;
        h1 += b;
        h2 += c;
        h3 += d;
        h4 += e;
    }

    std::array<uint8_t, 20> digest{};
    const uint32_t hashes[] = {h0, h1, h2, h3, h4};
    for (size_t i = 0; i < 5; ++i) {
        digest[i * 4] = static_cast<uint8_t>((hashes[i] >> 24) & 0xff);
        digest[i * 4 + 1] = static_cast<uint8_t>((hashes[i] >> 16) & 0xff);
        digest[i * 4 + 2] = static_cast<uint8_t>((hashes[i] >> 8) & 0xff);
        digest[i * 4 + 3] = static_cast<uint8_t>(hashes[i] & 0xff);
    }

    return digest;
}

static std::string base64Encode(const std::array<uint8_t, 20>& data) {
    constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output;
    output.reserve(((data.size() + 2) / 3) * 4);

    for (size_t i = 0; i < data.size(); i += 3) {
        const uint32_t octetA = data[i];
        const uint32_t octetB = i + 1 < data.size() ? data[i + 1] : 0;
        const uint32_t octetC = i + 2 < data.size() ? data[i + 2] : 0;
        const uint32_t triple = (octetA << 16) | (octetB << 8) | octetC;

        output.push_back(table[(triple >> 18) & 0x3f]);
        output.push_back(table[(triple >> 12) & 0x3f]);
        output.push_back(i + 1 < data.size() ? table[(triple >> 6) & 0x3f] : '=');
        output.push_back(i + 2 < data.size() ? table[triple & 0x3f] : '=');
    }

    return output;
}

static bool headerContainsToken(const liveserver::Request& request, const std::string& header, const std::string& token) {
    const liveserver::KVPair* value = request.getHeader(header);
    if (!value)
        return false;

    return liveserver::Helpers::toLower(value->getValue()).find(liveserver::Helpers::toLower(token)) != std::string::npos;
}

static bool isWebSocketUpgrade(const liveserver::Request& request) {
    return request.getMethod() == liveserver::GET
        && headerContainsToken(request, "Connection", "upgrade")
        && headerContainsToken(request, "Upgrade", "websocket")
        && request.getHeader("Sec-WebSocket-Key") != nullptr;
}

static std::string makeWebSocketAcceptKey(const std::string& clientKey) {
    constexpr std::string_view guid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    return base64Encode(sha1(clientKey + std::string(guid)));
}

static bool isWithinDirectory(const fs::path& root, const fs::path& target) {
    const fs::path canonicalRoot = fs::weakly_canonical(root);
    const fs::path canonicalTarget = fs::weakly_canonical(target);

    auto rootIt = canonicalRoot.begin();
    auto targetIt = canonicalTarget.begin();

    for (; rootIt != canonicalRoot.end(); ++rootIt, ++targetIt) {
        if (targetIt == canonicalTarget.end() || *rootIt != *targetIt)
            return false;
    }

    return true;
}

static std::string findHeader(const std::string& raw, const std::string& headerName) {
    std::string lowerRaw = liveserver::Helpers::toLower(raw);
    const std::string lowerName = liveserver::Helpers::toLower(headerName);

    const size_t pos = lowerRaw.find(lowerName + ": ");
    if (pos == std::string::npos) return "";

    const size_t valueStart = pos + headerName.size() + 2;
    const size_t valueEnd = lowerRaw.find("\r\n", valueStart);
    if (valueEnd == std::string::npos) return "";

    return raw.substr(valueStart, valueEnd - valueStart);
}

static bool isKeepAlive(const std::string& rawRequest) {
    const std::string conn = findHeader(rawRequest, "Connection");
    if (!conn.empty()) {
        const std::string lower = liveserver::Helpers::toLower(conn);
        return lower != "close";
    }

    return true;
}

struct ActiveConnectionGuard {
    std::atomic<int>& activeConnections;
    int clientFd;
    bool& socketClosed;

    ~ActiveConnectionGuard() {
        if (!socketClosed) {
            close(clientFd);
            socketClosed = true;
        }

        activeConnections.fetch_sub(1, std::memory_order_relaxed);
    }
};

std::string joinMethods(const std::set<liveserver::Method>& methods) {
    std::string result;

    for (auto it = methods.begin(); it != methods.end(); ++it) {
        if (it != methods.begin()) result += ", ";
        result += liveserver::RequestParser::methodToString(*it);
    }
    return result;
}

void handleOptions(const liveserver::Request& request, liveserver::Response& response, const std::vector<liveserver::Route>& routes) {
    std::set<liveserver::Method> allowed;

    for (const auto& route : routes) {
        std::unordered_map<std::string, std::string> params;

        if (liveserver::Helpers::matchRoute(route.getPath(), request.getPath(), params)) {
            allowed.insert(route.getMethod());

            if (route.getMethod() == liveserver::GET)
                allowed.insert(liveserver::HEAD);
        }
    }

    if (!allowed.empty())
        allowed.insert(liveserver::OPTIONS);

    if (allowed.empty()) {
        response.setStatus(404);
        return;
    }

    response.setStatus(204);
    response.setHeader("Allow", joinMethods(allowed));
    response.send("");
}

static std::optional<in_addr_t> ipv4AddressForHost(const std::string& host) {
    if (host.empty() || host == "0.0.0.0" || host == "*")
        return INADDR_ANY;

    if (host == "localhost")
        return htonl(INADDR_LOOPBACK);

    in_addr address{};
    if (inet_pton(AF_INET, host.c_str(), &address) == 1)
        return address.s_addr;

    return std::nullopt;
}

static std::string displayHostForUrl(const std::string& host) {
    if (host.empty() || host == "0.0.0.0" || host == "*")
        return "localhost";

    return host;
}

static void openBrowser(const std::string& url) {
    const pid_t pid = fork();
    if (pid != 0)
        return;

    execlp("xdg-open", "xdg-open", url.c_str(), static_cast<char*>(nullptr));
    _exit(127);
}

void liveserver::Server::shutdownSignalHandler(int) {
    requestGlobalShutdown();
}

void liveserver::Server::handleClient(int client_fd) {
    activeConnections.fetch_add(1, std::memory_order_relaxed);

    struct timeval timeout{};
    timeout.tv_sec = config.timeout;
    timeout.tv_usec = 0;
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    bool socketClosed = false;
    auto closeSocket = [&]() {
        if (socketClosed)
            return;

        close(client_fd);
        socketClosed = true;
    };

    ActiveConnectionGuard guard{activeConnections, client_fd, socketClosed};

    auto sendErrorAndClose = [&](int status, const std::string& message) {
        requestLog(client_fd, "Sending error: \"" + message + "\" with status: " + std::to_string(status) + " and closing connection.");

        Response response;
        response.setStatus(status);
        response.send(message);
        sendAll(client_fd, response.toRawResponse());
        closeSocket();
    };

    requestLog(client_fd, "Connection opened");

    bool keepAlive = true;
    size_t requestsReceived = 0;
    std::string pendingData;
    pendingData.reserve(config.requestChunkSize);
    while (keepAlive && !stopRequested.load()) {
        std::vector<char> buffer(config.requestChunkSize);
        std::string rawRequest;

        while (true) {
            size_t headerEnd = pendingData.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                size_t requestLength = headerEnd + 4;
                std::string headerBlock = pendingData.substr(0, requestLength);
                std::string contentLengthVal = findHeader(headerBlock, "Content-Length");
                try {
                    if (!contentLengthVal.empty())
                        requestLength += std::stoul(contentLengthVal);
                } catch (const std::exception&) {
                    sendErrorAndClose(400, "Bad Request");
                    return;
                }

                if (requestLength > config.maxRequestSize) {
                    sendErrorAndClose(413, "Payload Too Large");
                    return;
                }

                if (pendingData.size() >= requestLength) {
                    rawRequest = pendingData.substr(0, requestLength);
                    pendingData.erase(0, requestLength);
                    break;
                }
            }

            int bytes_read = recv(client_fd, buffer.data(), buffer.size(), 0);

            if (bytes_read < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                {
                    sendErrorAndClose(408, "Request Timeout");
                    return;
                }

                requestLog(client_fd, "No bytes read, closing connection");
                closeSocket();
                return;
            }

            if (bytes_read == 0) {
                requestLog(client_fd, "No bytes read, closing connection");
                closeSocket();
                return;
            }

            pendingData.append(buffer.data(), bytes_read);

            if (pendingData.size() > config.maxRequestSize) {
                sendErrorAndClose(413, "Payload Too Large");
                return;
            }
        }

        Request request;
        Response response;
        const auto requestStartedAt = std::chrono::steady_clock::now();

        try { request = RequestParser::parseRequest(rawRequest); } catch (...) {}

        request.setRelatedResponse(&response);
        response.setRelatedRequest(&request);
        response.setClientFd(client_fd);

        requestsReceived++;

        if (request.getIsValid() && isWebSocketUpgrade(request)) {
            WebSocketRoute* route = findWebSocketRoute(webSocketRoutes, request.getPath());
            if (!route) {
                sendErrorAndClose(404, "Not Found");
                return;
            }

            const KVPair* key = request.getHeader("Sec-WebSocket-Key");
            const std::string acceptKey = makeWebSocketAcceptKey(key->getValue());
            const std::string handshake =
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Accept: " + acceptKey + "\r\n"
                "\r\n";

            if (!sendAll(client_fd, handshake))
                return;

            struct timeval noTimeout{};
            setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &noTimeout, sizeof(noTimeout));

            requestLog(client_fd, "WebSocket upgraded on " + request.getPath());
            WebSocket socket{client_fd, config.maxWebSocketFrameSize, std::move(pendingData)};

            {
                std::lock_guard lock(activeWebSocketsMutex);
                activeWebSockets.insert(client_fd);
            }

            try {
                route->handler(socket);
            } catch (const std::exception& e) {
                std::cerr << e.what() << std::endl;
                socket.close(1011, "Internal server error");
            }

            {
                std::lock_guard lock(activeWebSocketsMutex);
                activeWebSockets.erase(client_fd);
            }

            return;
        }

        keepAlive = request.getIsValid() ? isKeepAlive(rawRequest) : false;

        if (requestsReceived >= config.maxRequestsPerConnection) {
            requestLog(client_fd, "Client has reached the maxRequestsPerConnection limit");
            keepAlive = false;
        }

        if (keepAlive) {
            requestLog(client_fd, "Connection should remain alive after this request");

            response.setHeader("Connection", "keep-alive");
            response.setHeader(
                "Keep-Alive",
                "timeout=" + std::to_string(config.timeout) + ", max=" + std::to_string(config.maxRequestsPerConnection)
            );
        } else {
            requestLog(client_fd, "Connection will close after this request");
            response.setHeader("Connection", "close");
        }

        if (request.getIsValid()) {
            Route* route = findRoute(routes, request.getMethod(), request.getPath());
            Route* routeHEAD = findRoute(routes, HEAD, request.getPath());
            Route* routeGET = findRoute(routes, GET, request.getPath());

            if (request.getMethod() == HEAD && !routeHEAD && routeGET) {
                request.markIsHEADFallback();
                route = routeGET;
            }

            if (request.getMethod() == OPTIONS)
                handleOptions(request, response, routes);

            if (route && !response.isFinalized()) {
                std::unordered_map<std::string, std::string> params;
                Helpers::matchRoute(route->getPath(), request.getPath(), params);
                request.setParams(KVList(params));

                try {
                    std::vector<MiddlewareFunc> chain;

                    chain.insert(chain.end(), globalMiddlewares.begin(), globalMiddlewares.end());
                    chain.insert(chain.end(), route->getMiddlewares().begin(), route->getMiddlewares().end());

                    size_t index = 0;
                    std::function<void()> next = [&]() {
                        if (index < chain.size()) {
                            auto& middleware = chain[index++];
                            middleware(request, response, next);
                        } else {
                            route->getHandler()(request, response);
                        }
                    };

                    next();

                } catch (std::exception& e) {
                    std::cerr << e.what() << std::endl;
                    response.setStatus(500);

                    if (config.sendExceptions)
                        response.send("Internal Server Error\nException details: " + std::string(e.what()));
                    else
                        response.send("Internal Server Error\nException details are hidden, set config.sendExceptions to true or check the output for exception details.");
                }

                if (request.getIsHEADFallback())
                    response.emptyBody();
            } else if (!response.isFinalized()) {
                bool fileFound = false;
                std::string requestPath = request.getPath();
                const std::string decodedRequestPath = Helpers::urlDecode(requestPath);
                auto sendStaticFile = [&](const fs::path& filePath) {
                    std::ifstream file(filePath, std::ios::binary);
                    if (!file)
                        return false;

                    std::string content((std::istreambuf_iterator<char>(file)),
                                        std::istreambuf_iterator<char>());

                    const std::string mimeType = Helpers::getMimeType(filePath.string());
                    if (config.liveReload && mimeType == "text/html")
                        content = LiveReloadClient::inject(std::move(content), config.liveReloadPath);

                    response.setStatus(200);
                    response.setHeader("Content-Type", mimeType);
                    response.setHeader("Content-Disposition", Helpers::contentDispositionForFile(filePath.filename().string()));
                    response.send(content);
                    return true;
                };

                if (decodedRequestPath.find("..") == std::string::npos) {
                    for (const auto& dir : staticDirectories) {
                        fs::path filePath = decodedRequestPath == "/" ? dir : dir / decodedRequestPath.substr(1);
                        fs::path indexPath = filePath / "index.html";

                        if (fs::exists(filePath) && fs::is_directory(filePath) && isWithinDirectory(dir, filePath)) {
                            if (fs::exists(indexPath) && fs::is_regular_file(indexPath) && isWithinDirectory(dir, indexPath)) {
                                filePath = indexPath;
                            } else {
                                std::string content = DirectoryListing::render(filePath, requestPath);

                                if (config.liveReload)
                                    content = LiveReloadClient::inject(std::move(content), config.liveReloadPath);

                                response.setStatus(200);
                                response.setHeader("Content-Type", "text/html; charset=utf-8");
                                response.send(content);
                                fileFound = true;
                                break;
                            }
                        }

                        if (fs::exists(filePath) && fs::is_regular_file(filePath) && isWithinDirectory(dir, filePath)) {
                            if (sendStaticFile(filePath)) {
                                fileFound = true;
                                break;
                            }
                        }
                    }

                    if (!fileFound && config.spaFallback && request.getMethod() == GET) {
                        for (const auto& dir : staticDirectories) {
                            const fs::path indexPath = dir / "index.html";
                            if (fs::exists(indexPath) && fs::is_regular_file(indexPath) && isWithinDirectory(dir, indexPath)) {
                                if (sendStaticFile(indexPath)) {
                                    fileFound = true;
                                    break;
                                }
                            }
                        }
                    }
                }

                if (!fileFound) {
                    response.setStatus(404);
                    response.send("Not Found");
                }
            }
        } else if (!response.isFinalized()) {
            response.setStatus(400);
            response.send("Bad Request");

            requestLog(client_fd, "Client sent unparsable request: " + rawRequest);
        }

        if (!response.hasBeenSent())
        {
            sendAll(client_fd, response.toRawResponse());
        } else
            requestLog(client_fd, "Response already been sent, likely streamed.");

        if (config.requestLogging && request.getIsValid()) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - requestStartedAt
            ).count();
            Logger::request(RequestParser::methodToString(request.getMethod()), request.getPath(), response.getStatusCode(), elapsed);
        }

        if (!keepAlive) break;
    }

    requestLog(client_fd, "Closing connection (loop exited)");
}

void liveserver::Server::start() {
    if (started) throw std::runtime_error("Cannot start an already running server");
    std::call_once(signalHandlerOnce, registerSignalHandlers);

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    int selectedPort = config.port;
    bool bound = false;
    const std::optional<in_addr_t> bindAddress = ipv4AddressForHost(config.host);
    if (!bindAddress) {
        Logger::error("Invalid host: " + config.host);
        close(server_fd);
        return;
    }

    for (int attempts = 0; attempts < 100; ++attempts) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = *bindAddress;
        address.sin_port = htons(selectedPort);

        if (bind(server_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0) {
            bound = true;
            config.port = selectedPort;
            break;
        }

        if (!config.autoSelectPort || errno != EADDRINUSE)
            break;

        selectedPort++;
    }

    if (!bound) {
        Logger::error("Could not bind server socket on port " + std::to_string(config.port));
        close(server_fd);
        return;
    }

    if (::listen(server_fd, SOMAXCONN) < 0) {
        perror("listen");
        close(server_fd);
        return;
    }

    threadPool = std::make_unique<ThreadPool>(config.maxThreads);
    started = true;
    const std::string url = "http://" + displayHostForUrl(config.host) + ":" + std::to_string(config.port);
    Logger::success("Serving on " + url);

    if (config.openBrowser)
        openBrowser(url);

    while (!stopRequested.load()) {
        if (globalShutdownRequested.load()) {
            shutdown();
            break;
        }

        sockaddr_in client{};
        socklen_t client_len = sizeof(client);

        int client_fd = accept(server_fd, reinterpret_cast<sockaddr*>(&client), &client_len);
        if (client_fd < 0) {
            if (stopRequested.load())
                break;

            perror("accept");
            continue;
        }

        int opt_nodelay = 1;
        setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &opt_nodelay, sizeof(opt_nodelay));

        threadPool->submit([this, client_fd]() {
            handleClient(client_fd);
        });
    }

    Logger::info("Shutting down...");

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(config.timeout + 3);
    while (activeConnections.load() > 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    if (activeConnections.load() == 0)
        Logger::success("All connections closed");
    else
        Logger::warn("Forcing stop with " + std::to_string(activeConnections.load()) + " active connection(s)");

    stopCompleted.store(true, std::memory_order_relaxed);
    threadPool->shutdown();

    Logger::success("Stopped");
}

void liveserver::Server::startNonBlocking() {
    if (started) throw std::runtime_error("Cannot start an already running server");

    std::thread(&Server::start, this).detach();
}

void liveserver::Server::requestLog(int client, const std::string &message) const {
    if (!config.verboseLogging) return;
    Logger::info("client " + std::to_string(client) + ": " + message);
}

void liveserver::Server::addRoute(const Method method, const std::string& path, const std::function<void(Request&, Response&)>& handler) {
    if (this->started) throw std::runtime_error("You cannot add routes after the server has started");

    const Route route{ method, Helpers::toLower(path), handler };
    routes.push_back(route);
}

void liveserver::Server::addRoute(const Method method, const std::string& path, const std::vector<MiddlewareFunc>& middleware, const RouteFunc& handler) {
    if (started) throw std::runtime_error("You cannot add routes after the server has started");

    const Route route{ method, Helpers::toLower(path), handler, middleware };
    routes.push_back(route);
}

void liveserver::Server::addWebSocket(const std::string& path, const WebSocketFunc& handler) {
    if (started) throw std::runtime_error("You cannot add WebSocket routes after the server has started");

    webSocketRoutes.push_back(WebSocketRoute{Helpers::toLower(path), handler});
}

void liveserver::Server::addMiddleware(const MiddlewareFunc& middleware) {
    if (started) throw std::runtime_error("You cannot add middleware after the server has started");

    globalMiddlewares.push_back(middleware);
}

void liveserver::Server::addStaticDirectory(const fs::path& directory) {
    if (!fs::is_directory(directory))
        throw std::invalid_argument("Invalid directory, please check the path");

    if (started)
        throw std::runtime_error("Cannot add static directory when server is running");

    staticDirectories.push_back(directory);
}

void liveserver::Server::shutdown() {
    if (!started || stopRequested.load()) return;
    stopRequested.store(true);

    if (server_fd != -1) {
        close(server_fd);
        server_fd = -1;
    }

    closeActiveWebSockets();

    while (!stopCompleted.load())
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

void liveserver::Server::closeActiveWebSockets() {
    std::vector<int> sockets;
    {
        std::lock_guard lock(activeWebSocketsMutex);
        sockets.assign(activeWebSockets.begin(), activeWebSockets.end());
    }

    for (const int fd : sockets)
        ::shutdown(fd, SHUT_RDWR);
}

void liveserver::Server::requestGlobalShutdown() {
    if (bool expected = false; !globalShutdownRequested.compare_exchange_strong(expected, true))
        return;

    std::lock_guard<std::mutex> lock(registryMutex);
    for (Server* server : registry) {
        if (!server)
            continue;

        server->stopRequested.store(true);
        if (server->server_fd != -1) {
            close(server->server_fd);
            server->server_fd = -1;
        }

        server->closeActiveWebSockets();
    }
}
