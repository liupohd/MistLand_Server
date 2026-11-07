#include "servercommon/Net.h"

#include <algorithm>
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

bool AskInstanceManager(const std::string& command, std::string& reply) {
    using namespace mistland::net;
    const Socket manager = ConnectLoopback(InstancePort);
    if (manager == InvalidSocket) return false;

    SetReceiveTimeout(manager, 2);
    const bool success =
        SendLine(manager, command) && ReceiveLine(manager, reply);
    Close(manager);
    return success;
}

std::string LookupWorld(const std::string& id) {
    if (!ValidWorldId(id)) return "ERR_INVALID_ID";

    std::string reply;
    if (!AskInstanceManager("WHERE " + id, reply)) {
        return "ERR_INSTANCE_MANAGER_OFFLINE";
    }

    // Only the dedicated Unreal server can mark its map as ready.
    if (reply.rfind("READY ", 0) == 0) {
        return "WORLD_READY " + reply.substr(6);
    }
    if (reply.rfind("PORT ", 0) == 0) {
        return "WORLD_PENDING " + reply.substr(5);
    }
    if (reply == "ERR_NOT_FOUND") return "WORLD_NOT_FOUND";
    return "ERR_WORLD_LOOKUP";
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

    std::string managerResponse;
    if (!AskInstanceManager("PING", managerResponse) ||
        managerResponse != "PONG") {
        std::cerr << "GatewayServer: InstanceManager nao respondeu. "
                     "Inicie pelo MistLand_Launcher.\n";
        return 1;
    }
    std::cout << "Gateway conectado ao InstanceManager.\n";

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
            std::string reply;
            if (command == "PING") {
                reply = "PONG";
            } else if (command == "INSTANCE_STATUS") {
                if (!AskInstanceManager("STATUS", reply)) {
                    reply = "ERR_INSTANCE_MANAGER_OFFLINE";
                } else if (reply.rfind("INSTANCES ", 0) != 0) {
                    reply = "ERR_INSTANCE_MANAGER_REPLY";
                }
            } else if (command.rfind("WORLD_LOOKUP ", 0) == 0) {
                reply = LookupWorld(command.substr(13));
            } else if (command.rfind("WORLD_HELLO ", 0) == 0) {
                const std::string worldId = command.substr(12);
                const std::string lookup = LookupWorld(worldId);
                // Local-only legacy handshake; not a public authentication API.
                if (lookup.rfind("WORLD_READY ", 0) == 0) {
                    reply = "WORLD_ACK";
                    std::cout << "World process recognized: " << worldId << '\n';
                } else {
                    reply = lookup;
                }
            } else {
                reply = "ERR_UNSUPPORTED";
            }
            net::SendLine(peer, reply);
        }
        net::Close(peer);
    }

    net::Close(listener);
    return 1;
}
