#include "servercommon/Net.h"

#include <iostream>
#include <string>

int main() {
    using namespace mistland;

    net::Runtime sockets;
    if (!sockets.Ready()) {
        std::cerr << "LoginServer: falha ao inicializar rede.\n";
        return 1;
    }

    const net::Socket listener = net::ListenLoopback(net::LoginPort);
    if (listener == net::InvalidSocket) {
        std::cerr << "LoginServer: nao foi possivel abrir 127.0.0.1:"
                  << net::LoginPort << ".\n";
        return 1;
    }

    std::cout << "MistLand LoginServer ouvindo 127.0.0.1:"
              << net::LoginPort << '\n';

    for (;;) {
        const net::Socket peer = accept(listener, nullptr, nullptr);
        if (peer == net::InvalidSocket) {
            std::cerr << "LoginServer: falha no accept.\n";
            break;
        }

        net::SetReceiveTimeout(peer, 3);
        std::string command;
        if (net::ReceiveLine(peer, command)) {
            if (command == "REGISTER_GATEWAY") {
                if (net::SendLine(peer, "LOGIN_ACK")) {
                    std::cout << "Gateway reconhecido na rede interna.\n";
                }
            } else if (command == "PING") {
                net::SendLine(peer, "PONG");
            } else {
                net::SendLine(peer, "ERR_UNSUPPORTED");
            }
        }
        net::Close(peer);
    }

    net::Close(listener);
    return 1;
}
