// SPDX-License-Identifier: Unlicense

#include "windows_runtime.hpp"

#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <optional>
#include <vector>
#endif

namespace reamier::host {

#ifdef _WIN32
namespace {
namespace fs = std::filesystem;
std::mutex loader_mutex;
bool loader_active = false;

std::wstring module_path(HMODULE module) {
    std::vector<wchar_t> buffer(512);
    for (;;) {
        const auto count = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (!count) throw std::runtime_error("Cannot determine the extension/runtime module path");
        if (count < buffer.size() - 1) return std::wstring(buffer.data(), count);
        if (buffer.size() >= 32768) throw std::runtime_error("Windows module path exceeds supported length");
        buffer.resize(std::min<std::size_t>(buffer.size() * 2, 32768));
    }
}

std::string windows_error(DWORD code) {
    wchar_t* text = nullptr;
    const auto length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
                                          | FORMAT_MESSAGE_IGNORE_INSERTS,
                                      nullptr, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    if (!length || !text) return "Windows error " + std::to_string(code);
    const auto bytes = WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(bytes), '\0');
    if (bytes) WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(length), result.data(), bytes, nullptr, nullptr);
    LocalFree(text);
    while (!result.empty() && (result.back() == '\r' || result.back() == '\n')) result.pop_back();
    return result.empty() ? "Windows error " + std::to_string(code) : result;
}

bool legacy_module_path_safe(const fs::path& root) {
    const auto longest_module = (root / L"lib" / L"mlt" / L"mltavformat.dll").native();
    return longest_module.size() < MAX_PATH
        && std::all_of(longest_module.begin(), longest_module.end(), [](wchar_t c) { return c > 0 && c < 128; });
}

fs::path compatible_module_root(const fs::path& root) {
    if (legacy_module_path_safe(root)) return root;
    // The pinned dlfcn-win32 dlopen uses LoadLibraryExA and MAX_PATH. Use a
    // real filesystem short-name alias where available, never a lossy ANSI
    // conversion of a Unicode path. Failure is explicit until that dependency
    // gains a verified UTF-8/wide path implementation.
    const auto needed = GetShortPathNameW(root.c_str(), nullptr, 0);
    if (needed) {
        std::vector<wchar_t> short_path(needed);
        const auto written = GetShortPathNameW(root.c_str(), short_path.data(), needed);
        if (written && written < needed) {
            const fs::path candidate(std::wstring(short_path.data(), written));
            if (legacy_module_path_safe(candidate)) return candidate;
        }
    }
    throw std::runtime_error("This MLT module loader requires an ASCII runtime path shorter than MAX_PATH; "
                             "no usable Windows short-path alias exists for " + root.u8string());
}

std::optional<std::string> environment_value(const char* name) {
    if (const char* value = std::getenv(name)) return std::string(value);
    return std::nullopt;
}

void restore_environment(const char* name, const std::optional<std::string>& previous,
                         const std::string& installed) noexcept {
    const char* current = std::getenv(name);
    // Preserve a later change made by another component.
    if (current && installed == current) _putenv_s(name, previous ? previous->c_str() : "");
}
} // namespace

class WindowsRuntime::Impl {
public:
    explicit Impl(const std::string& prefix) {
        std::lock_guard<std::mutex> lock(loader_mutex);
        if (loader_active) throw std::runtime_error("A ReaMier Windows runtime is already active");
        try {
            const auto physical_root = fs::canonical(fs::u8path(prefix));
            const auto root = compatible_module_root(physical_root);
            const auto bin = root / L"bin";
            const auto modules = root / L"lib" / L"mlt";
            for (const auto& path : {bin / L"mlt-7.dll", modules / L"mltcore.dll", modules / L"mltavformat.dll",
                                     root / L"share" / L"mlt" / L"profiles" / L"dv_pal"})
                if (!fs::is_regular_file(path)) throw std::runtime_error("Bundled MLT runtime file is missing: " + path.u8string());

            // Imports bind by DLL name inside a shared host process. A different
            // already-loaded build cannot be safely replaced by this loader.
            for (const auto& directory : {bin, modules}) {
                for (const auto& entry : fs::directory_iterator(directory)) {
                    if (!entry.is_regular_file()) continue;
                    auto extension = entry.path().extension().wstring();
                    std::transform(extension.begin(), extension.end(), extension.begin(), [](wchar_t c) {
                        return static_cast<wchar_t>(c >= L'A' && c <= L'Z' ? c - L'A' + L'a' : c);
                    });
                    if (extension != L".dll") continue;
                    if (HMODULE existing = GetModuleHandleW(entry.path().filename().c_str())) {
                        std::error_code error;
                        const fs::path loaded(module_path(existing));
                        if (!fs::equivalent(loaded, entry.path(), error) || error)
                            throw std::runtime_error("A conflicting runtime DLL is already loaded: " + loaded.u8string());
                    }
                }
            }
            for (const auto& directory : {bin, modules}) {
                const auto cookie = AddDllDirectory(directory.c_str());
                if (!cookie) throw std::runtime_error("Cannot add the private runtime directory: " + windows_error(GetLastError()));
                directories_.push_back(cookie);
            }
            for (const auto& dll : {bin / L"mlt-7.dll", modules / L"mltcore.dll", modules / L"mltavformat.dll"}) {
                const auto module = LoadLibraryExW(dll.c_str(), nullptr,
                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
                if (!module) throw std::runtime_error("Cannot load " + dll.u8string() + ": " + windows_error(GetLastError()));
                libraries_.push_back(module);
            }
            // Explicitly preload both modules with the above flags: upstream
            // dlfcn uses LOAD_WITH_ALTERED_SEARCH_PATH for its later dlopen, which
            // does not by itself adopt this AddDllDirectory search policy.
            repository_ = modules.u8string();
            data_ = (root / L"share" / L"mlt").u8string();
            previous_repository_ = environment_value("MLT_REPOSITORY");
            previous_data_ = environment_value("MLT_DATA");
            if (_putenv_s("MLT_REPOSITORY", repository_.c_str())) throw std::runtime_error("Cannot configure MLT_REPOSITORY");
            environment_installed_ = true;
            if (_putenv_s("MLT_DATA", data_.c_str())) throw std::runtime_error("Cannot configure MLT_DATA");
            loader_active = true;
            active_ = true;
        } catch (...) {
            cleanup();
            throw;
        }
    }

    ~Impl() {
        std::lock_guard<std::mutex> lock(loader_mutex);
        cleanup();
        if (active_) loader_active = false;
    }

private:
    void cleanup() noexcept {
        if (environment_installed_) {
            restore_environment("MLT_REPOSITORY", previous_repository_, repository_);
            restore_environment("MLT_DATA", previous_data_, data_);
        }
        for (auto module = libraries_.rbegin(); module != libraries_.rend(); ++module) FreeLibrary(*module);
        libraries_.clear();
        for (auto directory = directories_.rbegin(); directory != directories_.rend(); ++directory) RemoveDllDirectory(*directory);
        directories_.clear();
    }
    std::vector<HMODULE> libraries_;
    std::vector<DLL_DIRECTORY_COOKIE> directories_;
    std::optional<std::string> previous_repository_, previous_data_;
    std::string repository_, data_;
    bool environment_installed_ = false;
    bool active_ = false;
};

std::string WindowsRuntime::bundled_root(void* extension_module_handle) {
    if (!extension_module_handle) throw std::invalid_argument("Extension module handle is required");
    return (fs::path(module_path(static_cast<HMODULE>(extension_module_handle))).parent_path()
            / L"ReaMier" / L"runtime").u8string();
}

#else

class WindowsRuntime::Impl {
public:
    explicit Impl(const std::string&) {}
};
std::string WindowsRuntime::bundled_root(void*) {
    throw std::runtime_error("Windows runtime module discovery is only available on Windows");
}

#endif

WindowsRuntime::WindowsRuntime(std::string prefix) : impl_(std::make_unique<Impl>(std::move(prefix))) {}
WindowsRuntime::~WindowsRuntime() = default;

} // namespace reamier::host
