#include "servercommon/Net.h"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <string>

namespace {
bool ValidWorldId(const std::string& id) {
    return !id.empty() && id.size() <= 32 &&
           std::all_of(id.begin(), id.end(), [](unsigned char c) {
               return (c >= 'a' && c <= 'z') ||
                      (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') ||
                      c == '_' || c == '-';
           });
}
} // namespace

int main() {
    using namespace mistland;

    net::Runtime sockets;
    if (!sockets.Ready()) {
        std::cerr << "GatewayServer: falha ao inicializar rede.\n";
        return 1;
    }

    const net::Socket login = net::ConnectLoopback(net::LoginPort);
    if (login == net::InvalidSocket) {
        std::cerr << "GatewayServer: inicie o LoginServer primeiro.\n";
        return 1;
    }

    net::SetReceiveTimeout(login, 3);
    const bool registered = net::SendLine(login, "REGISTER_GATEWAY");
    std::string response;
    const bool acknowledged = registered &&
        net::ReceiveLine(login, response) && response == "LOGIN_ACK";
    net::Close(login);

    if (!acknowledged) {
        std::cerr << "GatewayServer: registro interno recusado.\n";
        return 1;
    }

    const net::Socket listener = net::ListenLoopback(net::GatewayPort);
    if (listener == net::InvalidSocket) {
        std::cerr << "GatewayServer: nao foi possivel abrir 127.0.0.1:"
                  << net::GatewayPort << ".\n";
        return 1;
    }

    std::cout << "MistLand GatewayServer ouvindo 127.0.0.1:"
              << net::GatewayPort << '\n';

    for (;;) {
        const net::Socket peer = accept(listener, nullptr, nullptr);
        if (peer == net::InvalidSocket) {
            std::cerr << "GatewayServer: falha no accept.\n";
            break;
        }

        net::SetReceiveTimeout(peer, 3);
        std::string command;
        if (net::ReceiveLine(peer, command)) {
            if (command == "PING") {
                net::SendLine(peer, "PONG");
            } else if (command.rfind("WORLD_HELLO ", 0) == 0 &&
                       ValidWorldId(command.substr(12))) {
                const std::string worldId = command.substr(12);
                if (net::SendLine(peer, "WORLD_ACK")) {
                    std::cout << "Handshake de world recebido: " << worldId << '\n';
                }
            } else {
                net::SendLine(peer, "ERR_UNSUPPORTED");
            }
        }
        net::Close(peer);
    }

    net::Close(listener);
    return 1;
}
