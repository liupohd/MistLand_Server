#include "servercommon/Net.h"

#include <climits>
#include <cctype>
#include <cstring>

#ifndef _WIN32
#include <sys/time.h>
#endif

namespace mistland::net {

Runtime::Runtime() {
#ifdef _WIN32
    WSADATA data{};
    ready_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#else
    ready_ = true;
#endif
}

Runtime::~Runtime() {
#ifdef _WIN32
    if (ready_) {
        WSACleanup();
    }
#endif
}

void Close(Socket socket) noexcept {
    if (socket == InvalidSocket) {
        return;
    }
#ifdef _WIN32
    closesocket(socket);
#else
    close(socket);
#endif
}

bool SetReceiveTimeout(Socket socket, int seconds) {
    if (seconds <= 0) {
        return false;
    }
#ifdef _WIN32
    const DWORD milliseconds = static_cast<DWORD>(seconds) * 1000;
    return setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO,
                      reinterpret_cast<const char*>(&milliseconds),
                      sizeof(milliseconds)) == 0;
#else
    const timeval timeout{seconds, 0};
    return setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO,
                      &timeout, sizeof(timeout)) == 0;
#endif
}

Socket ListenLoopback(std::uint16_t port) {
    Socket listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == InvalidSocket) {
        return InvalidSocket;
    }

#ifndef _WIN32
    const int reuse = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(listener, reinterpret_cast<const sockaddr*>(&address),
             sizeof(address)) != 0 || listen(listener, 32) != 0) {
        Close(listener);
        return InvalidSocket;
    }

    return listener;
}

Socket ConnectLoopback(std::uint16_t port) {
    Socket connection = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (connection == InvalidSocket) {
        return InvalidSocket;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (connect(connection, reinterpret_cast<const sockaddr*>(&address),
                sizeof(address)) != 0) {
        Close(connection);
        return InvalidSocket;
    }

    return connection;
}

bool SendLine(Socket connection, const std::string& line) {
    if (line.empty() || line.size() + 1 > MaximumLine ||
        line.find('\n') != std::string::npos ||
        line.find('\r') != std::string::npos) {
        return false;
    }

    const std::string frame = line + "\n";
    std::size_t sent = 0;
    while (sent < frame.size()) {
        const int remaining = static_cast<int>(frame.size() - sent);
        const int count = send(connection, frame.data() + sent, remaining, 0);
        if (count <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(count);
    }
    return true;
}

bool ReceiveLine(Socket connection, std::string& line) {
    line.clear();
    while (line.size() < MaximumLine) {
        char character = '\0';
        const int count = recv(connection, &character, 1, 0);
        if (count != 1) {
            return false;
        }
        if (character == '\n') {
            return !line.empty();
        }
        if (character == '\r') {
            continue;
        }
        if (static_cast<unsigned char>(character) < 0x20 ||
            static_cast<unsigned char>(character) > 0x7e) {
            return false;
        }
        line.push_back(character);
    }
    return false;
}

} // namespace mistland::net
