// SPDX-License-Identifier: GPL-3.0-or-later
// Run only from the installed resource tree with REAPER closed. A single
// locked append preserves unknown keys, local encodings, ACLs and custom order.
#include "toolbar_profile.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace fs = std::filesystem;
namespace {
bool host_stopped() {
#ifdef _WIN32
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool ok = Process32FirstW(snapshot, &entry) != 0;
    while (ok) {
        if (_wcsicmp(entry.szExeFile, L"reaper.exe") == 0) { ok = false; break; }
        if (!Process32NextW(snapshot, &entry)) {
            ok = GetLastError() == ERROR_NO_MORE_FILES;
            break;
        }
    }
    CloseHandle(snapshot);
    return ok;
#elif defined(__linux__)
    for (const auto& process : fs::directory_iterator("/proc")) {
        const auto name = process.path().filename().string();
        if (name.find_first_not_of("0123456789") != name.npos) continue;
        std::ifstream file(process.path() / "comm");
        std::string command;
        if (std::getline(file, command) && command == "reaper") return false;
    }
    return true;
#else
    return false; // Use REAPER's own import command on other systems.
#endif
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        if (argc != 1) return 2;
        if (!host_stopped()) return 3;
        const auto result = rm_toolbar::append_preset(fs::canonical(argv[0]).parent_path());
        if (result) std::fprintf(stderr,
            "ReaMier toolbar setup failed (%d). Close REAPER and check the resource directory, "
            "menu format, write access and free toolbars.\n", result);
        return result;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ReaMier toolbar setup: %s\n", e.what());
        return 4;
    }
}
