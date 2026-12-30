// SPDX-License-Identifier: GPL-3.0-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cwchar>

// A driver can block indefinitely inside vkCreateComputePipelines. Keep
// that failure in this disposable helper, never in Setup or the host.
static void CALLBACK timeout(PVOID, BOOLEAN) {
    TerminateProcess(GetCurrentProcess(), 4);
}

// Setup waits for this process only when explicitly requested. An unavailable
// cache (1), missing DLL (2) or incompatible extension (3) is non-fatal.
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) return 2;

    // UserPlugins\ReaMier\reamier_warmup.exe -> UserPlugins\reaper_reamier.dll
    // Never resolve modules from the working directory or PATH.
    constexpr DWORD capacity = 32768;
    wchar_t path[capacity];
    const DWORD n = GetModuleFileNameW(nullptr, path, capacity);
    if (!n || n >= capacity) return 2;
    auto leaf = std::wcsrchr(path, L'\\');
    if (!leaf) return 2;
    *leaf = 0;
    auto folder = std::wcsrchr(path, L'\\');
    if (!folder || wcscpy_s(folder, capacity - (folder - path), L"\\reaper_reamier.dll")) return 2;

    HANDLE timer{};
    if (!CreateTimerQueueTimer(&timer, nullptr, timeout, nullptr, 120000, 0, WT_EXECUTEONLYONCE)) return 4;
    const HMODULE plugin = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!plugin) return 2;
    const auto warm = GetProcAddress(plugin, "ReaMierWarmEffectCache");
    const int result = warm ? static_cast<int>(warm()) : 3;
    FreeLibrary(plugin);
    return result;
}
