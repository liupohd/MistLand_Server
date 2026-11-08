#include "servercommon/Net.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
constexpr std::uint16_t FirstWorldPort = 7800;
constexpr std::size_t MaxInstances = 16;
// Worlds send a heartbeat every 3 seconds. Ten seconds allows brief stalls
// but never exposes an expired READY route to the Gateway.
constexpr auto HeartbeatLease = std::chrono::seconds(10);
volatile std::sig_atomic_t stopRequested = 0;

#ifdef _WIN32
BOOL WINAPI ConsoleHandler(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT ||
        event == CTRL_CLOSE_EVENT || event == CTRL_SHUTDOWN_EVENT) {
        stopRequested = 1;
        return TRUE;
    }
    return FALSE;
}
#else
void OnSignal(int) { stopRequested = 1; }
#endif

struct Instance {
    std::string id;
    std::uint16_t port = 0;
    bool ready = false;
    std::string token;
    std::chrono::steady_clock::time_point lastHeartbeat{};
#ifdef _WIN32
    HANDLE handle = nullptr;
#else
    pid_t pid = -1;
#endif
};

fs::path ExecutableDirectory() {
#ifdef _WIN32
    std::array<wchar_t, 32768> buffer{};
    DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                      static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) return {};
    return fs::path(std::wstring(buffer.data(), length)).parent_path();
#else
    std::array<char, 4096> buffer{};
    ssize_t length = readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
    if (length <= 0) return {};
    return fs::path(std::string(buffer.data(), static_cast<std::size_t>(length)))
        .parent_path();
#endif
}

fs::path WorldExecutable(const fs::path& directory) {
#ifdef _WIN32
    const DWORD required = GetEnvironmentVariableW(L"MISTLAND_UNREAL_SERVER_EXE",
                                                   nullptr, 0);
    if (required > 1 && required <= 32768) {
        std::wstring buffer(required, L'\0');
        const DWORD count = GetEnvironmentVariableW(
            L"MISTLAND_UNREAL_SERVER_EXE", buffer.data(), required);
        if (count > 0 && count < required) {
            buffer.resize(count);
            return fs::path(buffer);
        }
    }
    return directory / L"MistLand_ClientServer.exe";
#else
    if (const char* value = std::getenv("MISTLAND_UNREAL_SERVER_EXE")) {
        if (*value) return fs::path(value);
    }
    return directory / "MistLand_ClientServer";
#endif
}

std::string NewLaunchToken() {
    // Development handshake nonce. For public deployments use authenticated
    // internal RPC with operating-system-backed secrets and TLS.
    std::random_device entropy;
    constexpr char Digits[] = "0123456789abcdef";
    std::string token;
    token.reserve(32);
    for (int i = 0; i < 16; ++i) {
        const unsigned int value = entropy() & 0xffu;
        token.push_back(Digits[(value >> 4) & 0xfu]);
        token.push_back(Digits[value & 0xfu]);
    }
    return token;
}

bool ValidId(const std::string& id) {
    return !id.empty() && id.size() <= 32 &&
           std::all_of(id.begin(), id.end(), [](unsigned char c) {
               return (c >= 'A' && c <= 'Z') ||
                      (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '-' || c == '_';
           });
}

bool IsRunning(Instance& instance) {
#ifdef _WIN32
    const DWORD result = WaitForSingleObject(instance.handle, 0);
    return result == WAIT_TIMEOUT;
#else
    int status = 0;
    return waitpid(instance.pid, &status, WNOHANG) == 0;
#endif
}

void CloseExited(Instance& instance) {
#ifdef _WIN32
    if (instance.handle) {
        CloseHandle(instance.handle);
        instance.handle = nullptr;
    }
#else
    // waitpid in IsRunning already reaped the exited child.
    instance.pid = -1;
#endif
}

void StopInstance(Instance& instance) {
#ifdef _WIN32
    if (instance.handle) {
        if (WaitForSingleObject(instance.handle, 0) == WAIT_TIMEOUT) {
            TerminateProcess(instance.handle, 0);
        }
        WaitForSingleObject(instance.handle, 2000);
        CloseHandle(instance.handle);
        instance.handle = nullptr;
    }
#else
    if (instance.pid > 0) {
        if (kill(instance.pid, SIGTERM) == 0) {
            bool finished = false;
            for (int n = 0; n < 20; ++n) {
                int status = 0;
                if (waitpid(instance.pid, &status, WNOHANG) != 0) {
                    finished = true;
                    break;
                }
                std::this_thread::sleep_for(100ms);
            }
            if (!finished) {
                kill(instance.pid, SIGKILL);
                waitpid(instance.pid, nullptr, 0);
            }
        } else {
            waitpid(instance.pid, nullptr, WNOHANG);
        }
        instance.pid = -1;
    }
#endif
}

bool LaunchInstance(const fs::path& executable, const std::string& id,
                    std::uint16_t port, const std::string& token,
                    Instance& instance) {
    const fs::path directory = executable.parent_path();
    if (directory.empty()) return false;
#ifdef _WIN32
    const std::wstring image = executable.wstring();
    std::wstring command = L"\"" + image + L"\" -port=" +
                           std::to_wstring(port) +
                           L" -InstanceId=" + std::wstring(id.begin(), id.end()) +
                           L" -InstanceToken=" + std::wstring(token.begin(), token.end());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const std::wstring working = directory.wstring();
    if (!CreateProcessW(image.c_str(), command.data(), nullptr, nullptr,
                        FALSE, CREATE_NO_WINDOW, nullptr, working.c_str(),
                        &startup, &process)) {
        std::cerr << "InstanceManager: falha ao iniciar Unreal (Win32 "
                  << GetLastError() << ").\n";
        return false;
    }
    CloseHandle(process.hThread);
    instance.handle = process.hProcess;
#else
    const std::string image = executable.string();
    const std::string argument = "-port=" + std::to_string(port);
    const std::string instanceArgument = "-InstanceId=" + id;
    const std::string tokenArgument = "-InstanceToken=" + token;
    const pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        if (chdir(directory.c_str()) != 0) _exit(127);
        execl(image.c_str(), image.c_str(), argument.c_str(),
              instanceArgument.c_str(), tokenArgument.c_str(),
              static_cast<char*>(nullptr));
        _exit(127);
    }
    instance.pid = pid;
#endif
    instance.id = id;
    instance.port = port;
    instance.ready = false;
    instance.token = token;
    instance.lastHeartbeat = {};
    return true;
}

void ReapExited(std::vector<Instance>& instances) {
    auto it = instances.begin();
    while (it != instances.end()) {
        if (IsRunning(*it)) {
            ++it;
        } else {
            std::cout << "World encerrou: " << it->id << " (" << it->port << ")\n";
            CloseExited(*it);
            it = instances.erase(it);
        }
    }
}

void ExpireStaleInstances(std::vector<Instance>& instances) {
    const auto now = std::chrono::steady_clock::now();
    for (Instance& instance : instances) {
        if (instance.ready && now - instance.lastHeartbeat >= HeartbeatLease) {
            instance.ready = false;
            std::cout << "World perdeu heartbeat: " << instance.id
                      << " porta " << instance.port
                      << "; marcando como PENDING.\n";
        }
    }
}

std::uint16_t FreePort(const std::vector<Instance>& instances) {
    for (std::uint16_t port = FirstWorldPort;
         port < FirstWorldPort + MaxInstances; ++port) {
        const bool occupied = std::any_of(
            instances.begin(), instances.end(),
            [port](const Instance& instance) { return instance.port == port; });
        if (!occupied) return port;
    }
    return 0;
}

std::string HandleCommand(const std::string& command,
                          std::vector<Instance>& instances,
                          const fs::path& executable) {
    if (command == "PING") return "PONG";
    if (command == "STATUS") return "INSTANCES " + std::to_string(instances.size());

    const bool isReady = command.rfind("READY ", 0) == 0;
    const bool isHeartbeat = command.rfind("HEARTBEAT ", 0) == 0;
    if (isReady || isHeartbeat) {
        // READY/HEARTBEAT <instanceId> <port> <launchToken>, loopback only.
        // A HEARTBEAT cannot make a world ready; only READY after StartPlay
        // or an explicit re-registration can restore an expired lease.
        const std::size_t prefixLength = isHeartbeat ? 10 : 6;
        const std::string errorFormat =
            isHeartbeat ? "ERR_HEARTBEAT_FORMAT" : "ERR_READY_FORMAT";
        const std::size_t first = command.find(' ', prefixLength);
        const std::size_t second = first == std::string::npos
            ? std::string::npos : command.find(' ', first + 1);
        if (first == std::string::npos || second == std::string::npos) {
            return errorFormat;
        }
        const std::string id =
            command.substr(prefixLength, first - prefixLength);
        const std::string portText =
            command.substr(first + 1, second - first - 1);
        const std::string token = command.substr(second + 1);
        if (!ValidId(id) || portText.empty() || portText.size() > 5 ||
            !std::all_of(portText.begin(), portText.end(), [](unsigned char ch) {
                return ch >= '0' && ch <= '9';
            }) ||
            token.size() != 32 ||
            !std::all_of(token.begin(), token.end(), [](unsigned char ch) {
                return (ch >= 'a' && ch <= 'f') ||
                       (ch >= 'A' && ch <= 'F') ||
                       (ch >= '0' && ch <= '9');
            })) {
            return errorFormat;
        }
        const auto it = std::find_if(instances.begin(), instances.end(),
            [&id](const Instance& instance) { return instance.id == id; });
        if (it == instances.end()) return "ERR_NOT_FOUND";
        if (std::to_string(it->port) != portText || it->token != token) {
            return isHeartbeat ? "ERR_HEARTBEAT_DENIED" : "ERR_READY_DENIED";
        }
        if (!IsRunning(*it)) return "ERR_NOT_RUNNING";
        if (isHeartbeat && !it->ready) return "ERR_NOT_READY";

        it->lastHeartbeat = std::chrono::steady_clock::now();
        if (isHeartbeat) return "HEARTBEAT_ACK";

        if (!it->ready) {
            std::cout << "World pronto: " << it->id << " porta " << it->port << '\n';
        }
        it->ready = true;
        return "READY_ACK";
    }

    if (command.rfind("WHERE ", 0) == 0) {
        const std::string id = command.substr(6);
        if (!ValidId(id)) return "ERR_INVALID_ID";
        const auto it = std::find_if(instances.begin(), instances.end(),
            [&id](const Instance& instance) { return instance.id == id; });
        if (it == instances.end()) return "ERR_NOT_FOUND";
        return std::string(it->ready ? "READY " : "PORT ") +
               std::to_string(it->port);
    }

    if (command.rfind("START ", 0) == 0) {
        const std::string id = command.substr(6);
        if (!ValidId(id)) return "ERR_INVALID_ID";
        for (const auto& existing : instances) {
            if (existing.id == id) return "ERR_EXISTS";
        }
        const std::uint16_t port = FreePort(instances);
        if (port == 0) return "ERR_FULL";
        std::error_code error;
        if (!fs::is_regular_file(executable, error)) return "ERR_UNREAL_MISSING";

        // Avoid claiming that a successful CreateProcess means the map has loaded.
        Instance instance{};
        const std::string token = NewLaunchToken();
        if (!LaunchInstance(executable, id, port, token, instance))
            return "ERR_START_FAILED";
        instances.push_back(instance);
        std::cout << "World iniciado: " << id << " porta " << port << '\n';
        return "SPAWNED " + std::to_string(port);
    }

    if (command.rfind("STOP ", 0) == 0) {
        const std::string id = command.substr(5);
        if (!ValidId(id)) return "ERR_INVALID_ID";
        const auto it = std::find_if(instances.begin(), instances.end(),
            [&id](const Instance& instance) { return instance.id == id; });
        if (it == instances.end()) return "ERR_NOT_FOUND";
        StopInstance(*it);
        instances.erase(it);
        std::cout << "World encerrado: " << id << '\n';
        return "STOPPED";
    }

    return "ERR_UNSUPPORTED";
}
} // namespace

int main() {
    using namespace mistland::net;
    Runtime sockets;
    if (!sockets.Ready()) {
        std::cerr << "InstanceManager: falha ao inicializar rede.\n";
        return 1;
    }

#ifdef _WIN32
    SetConsoleCtrlHandler(ConsoleHandler, TRUE);
#else
    std::signal(SIGINT, OnSignal);
    std::signal(SIGTERM, OnSignal);
    std::signal(SIGPIPE, SIG_IGN);
#endif

    const fs::path directory = ExecutableDirectory();
    if (directory.empty()) {
        std::cerr << "InstanceManager: pasta dos executaveis nao encontrada.\n";
        return 1;
    }

    const fs::path worldExecutable = WorldExecutable(directory);
    const Socket listener = ListenLoopback(InstancePort);
    if (listener == InvalidSocket) {
        std::cerr << "InstanceManager: nao foi possivel usar 127.0.0.1:"
                  << InstancePort << '\n';
        return 1;
    }

    std::vector<Instance> instances;
    instances.reserve(MaxInstances);
    std::cout << "InstanceManager ouvindo 127.0.0.1:" << InstancePort << '\n';

    // A persistent world is launched automatically once Unreal is packaged.
    std::error_code error;
    if (fs::is_regular_file(worldExecutable, error)) {
        std::cout << HandleCommand("START world", instances, worldExecutable) << '\n';
    } else {
        std::cout << "World Unreal ainda nao instalado: "
                  << worldExecutable.string() << '\n';
    }

    while (!stopRequested) {
        ReapExited(instances);
        ExpireStaleInstances(instances);
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(listener, &readable);
        timeval timeout{0, 500000};
#ifdef _WIN32
        const int selected = select(0, &readable, nullptr, nullptr, &timeout);
#else
        const int selected = select(listener + 1, &readable, nullptr, nullptr,
                                    &timeout);
#endif
        if (selected < 0) {
            if (!stopRequested) {
                std::cerr << "InstanceManager: falha no select.\n";
            }
            break;
        }
        if (selected == 0) continue;
        const Socket peer = accept(listener, nullptr, nullptr);
        if (peer == InvalidSocket) continue;
        SetReceiveTimeout(peer, 3);
        std::string request;
        if (ReceiveLine(peer, request)) {
            // A delayed command must not revive a lease that already expired.
            ExpireStaleInstances(instances);
            const std::string reply = HandleCommand(request, instances,
                                                    worldExecutable);
            SendLine(peer, reply);
        }
        Close(peer);
    }

    Close(listener);
    for (auto& instance : instances) StopInstance(instance);
    return 0;
}
