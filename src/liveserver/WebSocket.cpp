//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#include "WebSocket.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cstring>
#include <stdexcept>
#include <sys/socket.h>

namespace {
    bool sendAll(const int fd, const char* data, const size_t length) {
        size_t total = 0;
        while (total < length) {
            const ssize_t sent = send(fd, data + total, length - total, 0);
            if (sent <= 0)
                return false;

            total += static_cast<size_t>(sent);
        }

        return true;
    }

    uint64_t readBigEndian64(const unsigned char* bytes) {
        uint64_t value = 0;
        for (int i = 0; i < 8; ++i)
            value = (value << 8) | bytes[i];
        return value;
    }
}

liveserver::WebSocket::WebSocket(const int clientFd, const size_t maxFrameSize, std::string pendingData)
    : clientFd(clientFd), maxFrameSize(maxFrameSize), pendingData(std::move(pendingData)) {}

bool liveserver::WebSocket::recvExact(char* output, const size_t length) {
    size_t copied = 0;
    if (!pendingData.empty()) {
        copied = std::min(length, pendingData.size());
        std::memcpy(output, pendingData.data(), copied);
        pendingData.erase(0, copied);
    }

    while (copied < length) {
        const ssize_t received = recv(clientFd, output + copied, length - copied, 0);
        if (received <= 0) {
            open = false;
            return false;
        }

        copied += static_cast<size_t>(received);
    }

    return true;
}

bool liveserver::WebSocket::sendFrame(const uint8_t opcode, const std::string& payload) {
    if (!open)
        return false;

    std::lock_guard lock(sendMutex);

    std::string frame;
    frame.push_back(static_cast<char>(0x80 | opcode));

    if (payload.size() <= 125) {
        frame.push_back(static_cast<char>(payload.size()));
    } else if (payload.size() <= 65535) {
        frame.push_back(126);
        const uint16_t length = htons(static_cast<uint16_t>(payload.size()));
        frame.append(reinterpret_cast<const char*>(&length), sizeof(length));
    } else {
        frame.push_back(127);
        for (int shift = 56; shift >= 0; shift -= 8)
            frame.push_back(static_cast<char>((payload.size() >> shift) & 0xff));
    }

    frame += payload;
    if (!sendAll(clientFd, frame.data(), frame.size())) {
        open = false;
        return false;
    }

    return true;
}

std::optional<liveserver::WebSocketMessage> liveserver::WebSocket::receive() {
    unsigned char header[2]{};
    if (!recvExact(reinterpret_cast<char*>(header), sizeof(header)))
        return std::nullopt;

    const bool fin = (header[0] & 0x80) != 0;
    const uint8_t opcode = header[0] & 0x0f;
    const bool masked = (header[1] & 0x80) != 0;
    uint64_t payloadLength = header[1] & 0x7f;

    if (!fin || !masked) {
        close(1002, "Protocol error");
        return std::nullopt;
    }

    if (payloadLength == 126) {
        unsigned char lengthBytes[2]{};
        if (!recvExact(reinterpret_cast<char*>(lengthBytes), sizeof(lengthBytes)))
            return std::nullopt;
        payloadLength = (static_cast<uint16_t>(lengthBytes[0]) << 8) | lengthBytes[1];
    } else if (payloadLength == 127) {
        unsigned char lengthBytes[8]{};
        if (!recvExact(reinterpret_cast<char*>(lengthBytes), sizeof(lengthBytes)))
            return std::nullopt;
        payloadLength = readBigEndian64(lengthBytes);
    }

    if (payloadLength > maxFrameSize) {
        close(1009, "Message too large");
        return std::nullopt;
    }

    unsigned char mask[4]{};
    if (!recvExact(reinterpret_cast<char*>(mask), sizeof(mask)))
        return std::nullopt;

    std::string payload(payloadLength, '\0');
    if (payloadLength > 0 && !recvExact(payload.data(), static_cast<size_t>(payloadLength)))
        return std::nullopt;

    for (size_t i = 0; i < payload.size(); ++i)
        payload[i] = static_cast<char>(payload[i] ^ mask[i % 4]);

    switch (opcode) {
        case 0x1:
            return WebSocketMessage{WebSocketMessageType::Text, payload};
        case 0x2:
            return WebSocketMessage{WebSocketMessageType::Binary, payload};
        case 0x8:
            open = false;
            sendFrame(0x8, payload);
            return WebSocketMessage{WebSocketMessageType::Close, payload};
        case 0x9:
            sendPong(payload);
            return WebSocketMessage{WebSocketMessageType::Ping, payload};
        case 0xA:
            return WebSocketMessage{WebSocketMessageType::Pong, payload};
        default:
            close(1002, "Unsupported opcode");
            return std::nullopt;
    }
}

bool liveserver::WebSocket::sendText(const std::string& message) {
    return sendFrame(0x1, message);
}

bool liveserver::WebSocket::sendBinary(const std::string& data) {
    return sendFrame(0x2, data);
}

bool liveserver::WebSocket::sendPong(const std::string& data) {
    return sendFrame(0xA, data);
}

void liveserver::WebSocket::close(const uint16_t code, const std::string& reason) {
    if (!open)
        return;

    std::string payload;
    const uint16_t networkCode = htons(code);
    payload.append(reinterpret_cast<const char*>(&networkCode), sizeof(networkCode));
    payload += reason;
    sendFrame(0x8, payload);
    open = false;
}
