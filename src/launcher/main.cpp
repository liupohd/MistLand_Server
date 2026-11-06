#include "servercommon/Net.h"

#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <iostream>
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
volatile std::sig_atomic_t stopRequested = 0;

#ifdef _WIN32
BOOL WINAPI ConsoleHandler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT ||
        type == CTRL_CLOSE_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        stopRequested = 1;
        return TRUE;
    }
    return FALSE;
}
#else
void SignalHandler(int) { stopRequested = 1; }
#endif

struct Service {
    const char* name;
    const char* executable;
    bool required;
    std::uint16_t healthPort;
};

struct Child {
    std::string name;
    bool alive = false;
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

fs::path BinaryPath(const fs::path& directory, const char* executable) {
    fs::path result = directory / executable;
#ifdef _WIN32
    result += L".exe";
#endif
    return result;
}

bool PortInUse(std::uint16_t port) {
    using namespace mistland::net;
    const Socket connection = ConnectLoopback(port);
    if (connection == InvalidSocket) return false;
    Close(connection);
    return true;
}

bool Healthy(std::uint16_t port) {
    using namespace mistland::net;
    const Socket connection = ConnectLoopback(port);
    if (connection == InvalidSocket) return false;
    SetReceiveTimeout(connection, 1);
    std::string reply;
    bool ok = SendLine(connection, "PING") &&
              ReceiveLine(connection, reply) && reply == "PONG";
    Close(connection);
    return ok;
}

#ifdef _WIN32
bool Spawn(Child& child, const fs::path& executable,
           const fs::path& directory, HANDLE job) {
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION information{};
    const std::wstring image = executable.wstring();
    const std::wstring working = directory.wstring();
    std::wstring command = L"\"" + image + L"\"";
    if (!CreateProcessW(image.c_str(), command.data(), nullptr, nullptr,
                        FALSE, CREATE_SUSPENDED | CREATE_NEW_PROCESS_GROUP,
                        nullptr, working.c_str(), &startup, &information)) {
        std::cerr << "Nao foi possivel iniciar " << child.name
                  << " (Win32 " << GetLastError() << ")\n";
        return false;
    }
    if (!AssignProcessToJobObject(job, information.hProcess)) {
        const DWORD error = GetLastError();
        TerminateProcess(information.hProcess, 1);
        WaitForSingleObject(information.hProcess, 3000);
        CloseHandle(information.hThread);
        CloseHandle(information.hProcess);
        std::cerr << "Falha ao supervisionar " << child.name
                  << " (Win32 " << error << ")\n";
        return false;
    }
    child.handle = information.hProcess;
    child.alive = true;
    ResumeThread(information.hThread);
    CloseHandle(information.hThread);
    return true;
}
#else
bool Spawn(Child& child, const fs::path& executable,
           const fs::path&, int) {
    const std::string image = executable.string();
    const pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        execl(image.c_str(), image.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    child.pid = pid;
    child.alive = true;
    return true;
}
#endif

bool Exited(Child& child) {
    if (!child.alive) return true;
#ifdef _WIN32
    if (WaitForSingleObject(child.handle, 0) == WAIT_TIMEOUT) return false;
#else
    int status = 0;
    if (waitpid(child.pid, &status, WNOHANG) == 0) return false;
#endif
    child.alive = false;
    return true;
}

bool WaitForService(Child& child, std::uint16_t port) {
    auto deadline = std::chrono::steady_clock::now() + 8s;
    while (!stopRequested && std::chrono::steady_clock::now() < deadline) {
        if (Exited(child)) return false;
        if (Healthy(port)) return true;
        std::this_thread::sleep_for(150ms);
    }
    return false;
}

void StopAll(std::vector<Child>& children,
#ifdef _WIN32
             HANDLE job
#else
             int
#endif
) {
#ifdef _WIN32
    // Children are stateless in C03; closing the Job terminates them.
    CloseHandle(job);
    for (auto& child : children) {
        if (child.handle) {
            WaitForSingleObject(child.handle, 3000);
            CloseHandle(child.handle);
        }
        child.alive = false;
    }
#else
    for (auto& child : children) {
        if (child.alive) kill(child.pid, SIGTERM);
    }
    for (int attempt = 0; attempt < 20; ++attempt) {
        bool anyAlive = false;
        for (auto& child : children) {
            if (child.alive && !Exited(child)) anyAlive = true;
        }
        if (!anyAlive) return;
        std::this_thread::sleep_for(100ms);
    }
    for (auto& child : children) {
        if (child.alive) {
            kill(child.pid, SIGKILL);
            waitpid(child.pid, nullptr, 0);
            child.alive = false;
        }
    }
#endif
}
} // namespace

int main() {
    using namespace mistland;
    net::Runtime network;
    if (!network.Ready()) {
        std::cerr << "Falha ao inicializar rede.\n";
        return 1;
    }

#ifdef _WIN32
    SetConsoleCtrlHandler(ConsoleHandler, TRUE);
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                          &limits, sizeof(limits))) {
        std::cerr << "Falha ao criar gerenciador de processos.\n";
        if (job) CloseHandle(job);
        return 1;
    }
#else
    std::signal(SIGINT, SignalHandler);
    std::signal(SIGTERM, SignalHandler);
    std::signal(SIGPIPE, SIG_IGN);
    constexpr int job = 0;
#endif

    const fs::path directory = ExecutableDirectory();
    if (directory.empty() || PortInUse(net::LoginPort) ||
        PortInUse(net::GatewayPort)) {
        std::cerr << "Pasta invalida ou portas locais ja ocupadas. "
                     "Encerre os servidores existentes.\n";
#ifdef _WIN32
        CloseHandle(job);
#endif
        return 1;
    }

    constexpr std::array<Service, 6> services{{
        {"DataAccess",      "MistLand_DataAccess",      false, 0},
        {"LoginServer",     "MistLand_LoginServer",     true, net::LoginPort},
        {"GatewayServer",   "MistLand_GatewayServer",   true, net::GatewayPort},
        {"InstanceManager", "MistLand_InstanceManager", false, net::InstancePort},
        {"AutoServer",      "MistLand_AutoServer",      false, 0},
        {"WorldServer UE",  "MistLand_ClientServer",    false, 0},
    }};

    const bool hasInstanceManager =
        fs::exists(BinaryPath(directory, "MistLand_InstanceManager"));
    std::vector<Child> children;
    children.reserve(services.size());
    bool failed = false;

    std::cout << "MistLand Launcher: iniciando servicos...\n";
    for (const Service& service : services) {
        if (stopRequested) break;
        if (std::string(service.executable) == "MistLand_ClientServer" &&
            hasInstanceManager) {
            // InstanceManager starts individual Unreal worlds when available.
            continue;
        }
        const fs::path executable = BinaryPath(directory, service.executable);
        std::error_code error;
        if (!fs::is_regular_file(executable, error)) {
            if (service.required) {
                std::cerr << "Executavel obrigatorio nao encontrado: "
                          << executable.string() << '\n';
                failed = true;
                break;
            }
            continue;
        }

        Child child{};
        child.name = service.name;
        if (!Spawn(child, executable, directory, job)) {
            failed = true;
            break;
        }
        children.push_back(child);
        std::cout << "Iniciado: " << service.name << '\n';
        if (service.healthPort != 0) {
            if (!WaitForService(children.back(), service.healthPort)) {
                std::cerr << "Servico nao respondeu: " << service.name << '\n';
                failed = !stopRequested;
                break;
            }
        } else {
            std::this_thread::sleep_for(250ms);
            if (Exited(children.back())) {
                std::cerr << "Servico encerrou: " << service.name << '\n';
                failed = true;
                break;
            }
        }
    }

    if (!failed && !stopRequested) {
        std::cout << "Servidores ativos. Pressione Ctrl+C para encerrar.\n";
        while (!stopRequested) {
            for (auto& child : children) {
                if (Exited(child)) {
                    std::cerr << "Servico caiu: " << child.name << '\n';
                    failed = true;
                    stopRequested = 1;
                    break;
                }
            }
            std::this_thread::sleep_for(250ms);
        }
    }
    std::cout << "Encerrando servidores...\n";
    StopAll(children, job);
    return failed ? 1 : 0;
}
