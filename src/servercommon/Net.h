#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#endif

namespace mistland::net {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket InvalidSocket = INVALID_SOCKET;
#else
using Socket = int;
constexpr Socket InvalidSocket = -1;
#endif

constexpr std::uint16_t LoginPort = 42010;
constexpr std::uint16_t GatewayPort = 42020;
constexpr std::uint16_t InstancePort = 42030;
constexpr std::size_t MaximumLine = 256;

class Runtime final {
public:
    Runtime();
    ~Runtime();

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    bool Ready() const noexcept { return ready_; }

private:
    bool ready_ = false;
};

Socket ListenLoopback(std::uint16_t port);
Socket ConnectLoopback(std::uint16_t port);
void Close(Socket socket) noexcept;
bool SetReceiveTimeout(Socket socket, int seconds);
bool SendLine(Socket socket, const std::string& line);
bool ReceiveLine(Socket socket, std::string& line);

} // namespace mistland::net
