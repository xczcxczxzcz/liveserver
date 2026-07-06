//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#ifndef LIVESERVER_WEBSOCKET_H
#define LIVESERVER_WEBSOCKET_H

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

namespace liveserver {
    enum class WebSocketMessageType {
        Text,
        Binary,
        Close,
        Ping,
        Pong
    };

    struct WebSocketMessage {
        WebSocketMessageType type;
        std::string data;
    };

    class WebSocket {
    private:
        int clientFd;
        bool open = true;
        size_t maxFrameSize;
        std::string pendingData;
        std::mutex sendMutex;

        bool sendFrame(uint8_t opcode, const std::string& payload);
        bool recvExact(char* output, size_t length);

    public:
        WebSocket(int clientFd, size_t maxFrameSize, std::string pendingData = {});

        [[nodiscard]] bool isOpen() const { return open; }
        [[nodiscard]] int getClientFd() const { return clientFd; }

        std::optional<WebSocketMessage> receive();
        bool sendText(const std::string& message);
        bool sendBinary(const std::string& data);
        bool sendPong(const std::string& data = "");
        void close(uint16_t code = 1000, const std::string& reason = "");
    };
}

#endif //LIVESERVER_WEBSOCKET_H
