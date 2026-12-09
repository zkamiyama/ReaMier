// SPDX-License-Identifier: Unlicense
#include "process.hpp"
#include <algorithm>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

namespace reamier::host {
ProcessResult run_process(const std::vector<std::string>& argv, std::chrono::seconds timeout,
                          const std::atomic<bool>* cancel) {
    if (argv.empty()) throw std::invalid_argument("An executable is required");
    for (const auto& arg : argv) if (arg.find('\0') != std::string::npos)
        throw std::invalid_argument("NUL byte in process argument");
    ProcessResult result{-1, {}};
    constexpr std::size_t output_limit = 1024 * 1024;
#ifdef _WIN32
    auto widen = [](const std::string& value) {
        const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, nullptr, 0);
        if (!n) throw std::invalid_argument("Invalid UTF-8 process argument");
        std::wstring wide(static_cast<std::size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, wide.data(), n);
        wide.pop_back();
        return wide;
    };
    std::wstring command;
    for (const auto& arg : argv) {
        if (!command.empty()) command += L' ';
        command += L'"';
        std::size_t backslashes = 0;
        for (const auto ch : widen(arg)) {
            if (ch == L'\\') { ++backslashes; continue; }
            command.append(backslashes * (ch == L'"' ? 2 : 1), L'\\');
            backslashes = 0;
            if (ch == L'"') command += L'\\';
            command += ch;
        }
        command.append(backslashes * 2, L'\\');
        command += L'"';
    }
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE read_pipe = nullptr, write_pipe = nullptr;
    if (!CreatePipe(&read_pipe, &write_pipe, &security, 0)) throw std::runtime_error("CreatePipe failed");
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);
    HANDLE null_input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = null_input;
    startup.hStdOutput = startup.hStdError = write_pipe;
    PROCESS_INFORMATION process{};
    const BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &startup, &process);
    CloseHandle(write_pipe);
    CloseHandle(null_input);
    if (!ok) { CloseHandle(read_pipe); throw std::runtime_error("Cannot start " + argv.front()); }
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
        !AssignProcessToJobObject(job, process.hProcess)) {
        TerminateProcess(process.hProcess, 125);
        WaitForSingleObject(process.hProcess, 5000);
        if (job) CloseHandle(job);
        CloseHandle(read_pipe); CloseHandle(process.hThread); CloseHandle(process.hProcess);
        throw std::runtime_error("Cannot isolate normalization process lifetime");
    }
    ResumeThread(process.hThread);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    bool timed_out = false;
    for (;;) {
        DWORD available = 0;
        while (PeekNamedPipe(read_pipe, nullptr, 0, nullptr, &available, nullptr) && available) {
            char buf[4096]; DWORD got = 0;
            if (!ReadFile(read_pipe, buf, sizeof(buf), &got, nullptr)) break;
            if (result.output.size() < output_limit)
                result.output.append(buf, std::min<std::size_t>(got, output_limit - result.output.size()));
        }
        if (WaitForSingleObject(process.hProcess, 10) == WAIT_OBJECT_0) {
            if (!PeekNamedPipe(read_pipe, nullptr, 0, nullptr, &available, nullptr) || !available) break;
        }
        if ((cancel && cancel->load()) || std::chrono::steady_clock::now() > deadline) {
            timed_out = true; TerminateJobObject(job, 124); WaitForSingleObject(process.hProcess, 5000); break;
        }
    }
    DWORD code = 0; GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(read_pipe); CloseHandle(process.hThread); CloseHandle(process.hProcess);
    CloseHandle(job);
    result.exit_code = timed_out ? 124 : static_cast<int>(code);
#else
    int pipes[2];
    if (pipe(pipes)) throw std::runtime_error("pipe failed");
    fcntl(pipes[0], F_SETFD, FD_CLOEXEC);
    fcntl(pipes[1], F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, pipes[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, pipes[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions, pipes[0]);
    posix_spawn_file_actions_addclose(&actions, pipes[1]);
    std::vector<char*> args;
    for (const auto& arg : argv) args.push_back(const_cast<char*>(arg.c_str()));
    args.push_back(nullptr);
    pid_t child = 0;
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);
    const int spawned = posix_spawnp(&child, args[0], &actions, &attributes, args.data(), environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    close(pipes[1]);
    if (spawned) { close(pipes[0]); throw std::runtime_error("Cannot start " + argv.front()); }
    fcntl(pipes[0], F_SETFL, fcntl(pipes[0], F_GETFL) | O_NONBLOCK);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    int status = 0;
    bool exited = false, eof = false, timed_out = false;
    while (!exited || !eof) {
        char buf[4096];
        for (;;) {
            const auto got = read(pipes[0], buf, sizeof(buf));
            if (got == 0) { eof = true; break; }
            if (got < 0) { if (errno == EINTR) continue; break; }
            if (result.output.size() < output_limit)
                result.output.append(buf, std::min<std::size_t>(static_cast<std::size_t>(got), output_limit - result.output.size()));
        }
        if (!exited) exited = waitpid(child, &status, WNOHANG) == child;
        if ((cancel && cancel->load()) || std::chrono::steady_clock::now() > deadline) {
            timed_out = true; kill(-child, SIGKILL); if (!exited) waitpid(child, &status, 0); break;
        }
        if (!exited || !eof) { pollfd fd{pipes[0], POLLIN, 0}; poll(&fd, 1, 10); }
    }
    close(pipes[0]);
    result.exit_code = timed_out ? 124 : WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
#endif
    return result;
}
} // namespace reamier::host
