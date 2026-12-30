// SPDX-License-Identifier: GPL-3.0-or-later
// Run only from the installed resource tree with REAPER closed. A single
// locked append preserves unknown keys, local encodings, ACLs and custom order.
#include "toolbar_install.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <io.h>
#include <share.h>
#else
#include <sys/file.h>
#include <unistd.h>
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

int install(const fs::path& folder) {
    const auto root = folder.parent_path().parent_path();
    const auto path = root / "reaper-menu.ini";
    if (!fs::is_regular_file(root / "reaper.ini") || fs::is_symlink(path) ||
        (fs::exists(path) && !fs::is_regular_file(path))) return 2;
    std::ifstream source(folder / "toolbar" / "ReaMier.ReaperMenu", std::ios::binary);
    std::string preset{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
    constexpr std::string_view header = "[Floating toolbar 1]";
    if (source.bad() || preset.compare(0, header.size(), header) != 0 ||
        preset.find('[', 1) != preset.npos || rm_toolbar::installed_slot(preset) != 1)
        return 2;
    if (!host_stopped()) return 3;
#ifdef _WIN32
    FILE* raw = _wfsopen(path.c_str(), L"a+b", _SH_DENYRW);
#else
    FILE* raw = std::fopen(path.c_str(), "a+b");
#endif
    if (!raw) return 4;
    std::unique_ptr<FILE, int(*)(FILE*)> file(raw, &std::fclose);
    if (std::setvbuf(raw, nullptr, _IONBF, 0)) return 4;
#ifndef _WIN32
    if (flock(fileno(raw), LOCK_EX | LOCK_NB) != 0) return 4;
#endif
    if (std::fseek(raw, 0, SEEK_END)) return 4;
    const long length = std::ftell(raw);
    if (length < 0 || length > 16 * 1024 * 1024 || std::fseek(raw, 0, SEEK_SET)) return 4;
    std::string contents(static_cast<std::size_t>(length), '\0');
    if (std::fread(contents.data(), 1, contents.size(), raw) != contents.size()) return 4;
    const auto menu = rm_toolbar::scan(contents);
    if (!menu.valid) return 4;
    if (menu.installed) return 0;
    const int slot = rm_toolbar::free_slot(menu.occupied);
    if (!slot) return 5;
    preset.replace(header.size() - 2, 1, std::to_string(slot));
    if (length > 0) preset.insert(0, "\r\n");
    if (std::fseek(raw, 0, SEEK_END) || std::ftell(raw) != length) return 4;
    if (std::fwrite(preset.data(), 1, preset.size(), raw) != preset.size()) {
#ifdef _WIN32
        _chsize_s(_fileno(raw), length);
#else
        if (ftruncate(fileno(raw), length)) std::perror("toolbar rollback");
#endif
        return 4;
    }
    std::printf("ReaMier: Floating toolbar %d\n", slot);
    return 0;
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        if (argc != 1) return 2;
        const auto result = install(fs::canonical(argv[0]).parent_path());
        if (result) std::fprintf(stderr,
            "ReaMier toolbar setup failed (%d). Close REAPER and check the resource directory, "
            "menu format, write access and free toolbars.\n", result);
        return result;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ReaMier toolbar setup: %s\n", e.what());
        return 4;
    }
}
