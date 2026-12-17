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
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <vector>

extern "C" {
#include <libavcodec/version.h>
#include <libavfilter/version.h>
#include <libavformat/version.h>
#include <libavutil/version.h>
#include <libswresample/version.h>
#include <libswscale/version.h>
}
#endif

namespace reamier::host {

#ifdef _WIN32
namespace {
namespace fs = std::filesystem;
std::mutex loader_mutex;
bool loader_active = false;

// GetModuleHandleW returns a borrowed handle. Pin a normal reference while
// inspecting it so a concurrent host FreeLibrary cannot invalidate the call.
class LoadedModule {
public:
    explicit LoadedModule(const wchar_t* name) { GetModuleHandleExW(0, name, &module_); }
    ~LoadedModule() { if (module_) FreeLibrary(module_); }
    LoadedModule(const LoadedModule&) = delete;
    LoadedModule& operator=(const LoadedModule&) = delete;
    LoadedModule(LoadedModule&& other) noexcept : module_(std::exchange(other.module_, nullptr)) {}
    HMODULE get() const { return module_; }
private:
    HMODULE module_ = nullptr;
};

struct FfmpegSpec {
    const char* stem;
    unsigned version;
    std::wstring filename() const {
        const std::string name = std::string(stem) + "-" + std::to_string(version >> 16) + ".dll";
        return std::wstring(name.begin(), name.end());
    }
};

// Use the headers from the same dependency prefix that built MLT. FFmpeg's
// public ABI is backward compatible within a major version, not across one.
const std::array<FfmpegSpec, 6> ffmpeg_specs{{
    {"avutil", LIBAVUTIL_VERSION_INT}, {"swresample", LIBSWRESAMPLE_VERSION_INT},
    {"swscale", LIBSWSCALE_VERSION_INT}, {"avcodec", LIBAVCODEC_VERSION_INT},
    {"avformat", LIBAVFORMAT_VERSION_INT}, {"avfilter", LIBAVFILTER_VERSION_INT},
}};

std::string version_text(unsigned version) {
    return std::to_string(version >> 16) + "." + std::to_string((version >> 8) & 255)
           + "." + std::to_string(version & 255);
}

bool equivalent_file(const fs::path& a, const fs::path& b) {
    std::error_code error;
    return fs::equivalent(a, b, error) && !error;
}

bool identical_file_contents(const fs::path& a, const fs::path& b) {
    std::error_code error;
    const auto a_size = fs::file_size(a, error);
    if (error) return false;
    const auto b_size = fs::file_size(b, error);
    if (error || a_size != b_size) return false;
    std::ifstream left(a, std::ios::binary), right(b, std::ios::binary);
    if (!left || !right) return false;
    std::array<char, 65536> l{}, r{};
    while (left) {
        left.read(l.data(), static_cast<std::streamsize>(l.size()));
        right.read(r.data(), static_cast<std::streamsize>(r.size()));
        if (left.gcount() != right.gcount()
            || !std::equal(l.begin(), l.begin() + left.gcount(), r.begin())) return false;
    }
    return left.eof() && right.eof();
}

bool ffmpeg_filename(const fs::path& file) {
    const auto name = file.filename().wstring();
    return std::any_of(ffmpeg_specs.begin(), ffmpeg_specs.end(), [&](const auto& spec) {
        return _wcsicmp(name.c_str(), spec.filename().c_str()) == 0;
    });
}

unsigned validate_ffmpeg_version(HMODULE module, const FfmpegSpec& spec) {
    const auto symbol = std::string(spec.stem) + "_version";
    const auto get_version = reinterpret_cast<unsigned (*)()>(GetProcAddress(module, symbol.c_str()));
    if (!get_version) throw std::runtime_error("Host FFmpeg library has no " + symbol);
    const auto version = get_version();
    if ((version >> 16) != (spec.version >> 16) || version < spec.version)
        throw std::runtime_error("Incompatible host FFmpeg " + std::string(spec.stem) + " version "
                                 + version_text(version) + "; MLT requires at least "
                                 + version_text(spec.version) + " with the same ABI major");
    return version;
}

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
    explicit Impl(const std::string& prefix, const std::vector<std::string>& host_directories) {
        std::lock_guard<std::mutex> lock(loader_mutex);
        if (loader_active) throw std::runtime_error("A ReaMier Windows runtime is already active");
        try {
            libraries_.reserve(ffmpeg_specs.size() + 5);
            directories_.reserve(3);
            const auto physical_root = fs::canonical(fs::u8path(prefix));
            const auto root = compatible_module_root(physical_root);
            const auto bin = root / L"bin";
            const auto modules = root / L"lib" / L"mlt";
            for (const auto& path : {bin / L"mlt-7.dll", modules / L"mltcore.dll", modules / L"mltavformat.dll",
                                     root / L"share" / L"mlt" / L"profiles" / L"dv_pal"})
                if (!fs::is_regular_file(path)) throw std::runtime_error("Bundled MLT runtime file is missing: " + path.u8string());

            check_non_ffmpeg_conflicts(bin, modules);
            for (const auto& directory : {bin, modules}) {
                const auto cookie = AddDllDirectory(directory.c_str());
                if (!cookie) throw std::runtime_error("Cannot add the private runtime directory: " + windows_error(GetLastError()));
                directories_.push_back(cookie);
            }
            select_ffmpeg(bin, host_directories);
            // A shared FFmpeg may itself load dependencies. It must not replace
            // MLT's runtime or bind a different build of another bundled DLL.
            check_non_ffmpeg_conflicts(bin, modules);
            for (const auto& dll : {bin / L"mlt-7.dll", modules / L"mltcore.dll", modules / L"mltavformat.dll", modules / L"mltopenfx.dll", modules / L"mltplacebo.dll"}) {
                const auto module = LoadLibraryExW(dll.c_str(), nullptr,
                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
                if (!module) throw std::runtime_error("Cannot load " + dll.u8string() + ": " + windows_error(GetLastError()));
                libraries_.push_back(module);
            }
            // Explicitly preload the modules with the above flags: upstream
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

    WindowsRuntimeDiagnostics diagnostics;

private:
    void check_non_ffmpeg_conflicts(const fs::path& bin, const fs::path& modules) {
        for (const auto& directory : {bin, modules}) {
            for (const auto& entry : fs::directory_iterator(directory)) {
                if (!entry.is_regular_file() || ffmpeg_filename(entry.path())) continue;
                auto extension = entry.path().extension().wstring();
                if (_wcsicmp(extension.c_str(), L".dll") != 0) continue;
                const LoadedModule reference(entry.path().filename().c_str());
                if (HMODULE existing = reference.get()) {
                    const fs::path loaded(module_path(existing));
                    if (equivalent_file(loaded, entry.path())) continue;
                    const auto name = entry.path().filename().wstring();
                    // An identical support DLL can accompany a relocated host
                    // FFmpeg. MLT itself is always our exact private module.
                    const bool mlt_module = name.size() >= 3 && _wcsnicmp(name.c_str(), L"mlt", 3) == 0;
                    if (!mlt_module && identical_file_contents(loaded, entry.path())) continue;
                    throw std::runtime_error("A conflicting runtime DLL is already loaded: " + loaded.u8string());
                }
            }
        }
    }

    static bool complete_ffmpeg_directory(const fs::path& directory) {
        return std::all_of(ffmpeg_specs.begin(), ffmpeg_specs.end(), [&](const auto& spec) {
            std::error_code error;
            return fs::is_regular_file(directory / spec.filename(), error) && !error;
        });
    }

    void load_ffmpeg_set(const fs::path& directory, const std::string& source) {
        if (!complete_ffmpeg_directory(directory))
            throw std::runtime_error("The host FFmpeg directory does not contain the complete compatible library set: "
                                     + directory.u8string());
        std::vector<HMODULE> pending;
        std::vector<RuntimeLibrary> records;
        std::string configuration;
        pending.reserve(ffmpeg_specs.size());
        records.reserve(ffmpeg_specs.size());
        libraries_.reserve(libraries_.size() + ffmpeg_specs.size());
        directories_.reserve(directories_.size() + 1);
        auto cookie = AddDllDirectory(directory.c_str());
        if (!cookie) throw std::runtime_error("Cannot register the selected FFmpeg directory");
        try {
            for (const auto& spec : ffmpeg_specs) {
                const auto path = directory / spec.filename();
                const LoadedModule reference(spec.filename().c_str());
                if (HMODULE existing = reference.get()) {
                    if (!equivalent_file(fs::path(module_path(existing)), path))
                        throw std::runtime_error("FFmpeg libraries are already loaded from different directories");
                    validate_ffmpeg_version(existing, spec);
                }
                const auto module = LoadLibraryExW(path.c_str(), nullptr,
                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
                if (!module) throw std::runtime_error("Cannot load the selected FFmpeg library "
                                                       + path.u8string() + ": " + windows_error(GetLastError()));
                pending.push_back(module); // Own a reference even when the host loaded it first.
                if (!equivalent_file(fs::path(module_path(module)), path))
                    throw std::runtime_error("Windows bound a different FFmpeg library than the selected set");
                const auto version = validate_ffmpeg_version(module, spec);
                const auto configuration_symbol = std::string(spec.stem) + "_configuration";
                const auto get_configuration = reinterpret_cast<const char* (*)()>(GetProcAddress(module, configuration_symbol.c_str()));
                if (!get_configuration || !get_configuration())
                    throw std::runtime_error("Selected FFmpeg library has no build configuration");
                const std::string actual_configuration(get_configuration());
                if (!configuration.empty() && actual_configuration != configuration)
                    throw std::runtime_error("The selected FFmpeg libraries have inconsistent build configurations");
                configuration = actual_configuration;
                records.push_back({path.filename().u8string(), fs::path(module_path(module)).u8string(), version, spec.version});
            }
            WindowsRuntimeDiagnostics next;
            next.ffmpeg_source = source;
            next.ffmpeg_directory = directory.u8string();
            next.ffmpeg_libraries = std::move(records);
            // All potentially allocating preparation is complete. Transfer
            // each owned handle/cookie once, before publishing diagnostics.
            libraries_.insert(libraries_.end(), pending.begin(), pending.end());
            pending.clear();
            directories_.push_back(cookie);
            cookie = nullptr;
            diagnostics = std::move(next);
        } catch (...) {
            for (auto it = pending.rbegin(); it != pending.rend(); ++it) FreeLibrary(*it);
            if (cookie) RemoveDllDirectory(cookie);
            throw;
        }
    }

    void select_ffmpeg(const fs::path& bundled, const std::vector<std::string>& host_directories) {
        std::optional<fs::path> loaded_root;
        std::vector<LoadedModule> references;
        references.reserve(ffmpeg_specs.size());
        for (const auto& spec : ffmpeg_specs) {
            references.emplace_back(spec.filename().c_str());
            if (HMODULE existing = references.back().get()) {
                validate_ffmpeg_version(existing, spec);
                const auto directory = fs::path(module_path(existing)).parent_path();
                if (loaded_root && !equivalent_file(*loaded_root, directory))
                    throw std::runtime_error("FFmpeg libraries are already loaded from different directories");
                loaded_root = directory;
            }
        }
        if (loaded_root) {
            load_ffmpeg_set(*loaded_root, equivalent_file(*loaded_root, bundled) ? "bundled" : "host-loaded");
            diagnostics.selection_reason = "Reused the already-loaded coherent FFmpeg set after ABI and version validation";
            return;
        }
        std::string rejected;
        for (const auto& candidate : host_directories) {
            std::error_code error;
            const auto directory = fs::canonical(fs::u8path(candidate), error);
            if (error || !complete_ffmpeg_directory(directory) || equivalent_file(directory, bundled)) continue;
            try {
                load_ffmpeg_set(directory, "reaper-directory");
                diagnostics.selection_reason = "Selected a compatible FFmpeg set from a REAPER installation directory";
                return;
            } catch (const std::exception& failure) {
                rejected = failure.what();
            }
        }
        load_ffmpeg_set(bundled, "bundled");
        diagnostics.selection_reason = rejected.empty()
            ? "No complete compatible host FFmpeg set was found; using the bundled set"
            : "Host FFmpeg candidate rejected: " + rejected + "; using the bundled set";
    }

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
    explicit Impl(const std::string&, const std::vector<std::string>&) {}
    WindowsRuntimeDiagnostics diagnostics{"system", {}, "MLT uses the platform shared-library loader", {}};
};
std::string WindowsRuntime::bundled_root(void*) {
    throw std::runtime_error("Windows runtime module discovery is only available on Windows");
}

#endif

WindowsRuntime::WindowsRuntime(std::string prefix, std::vector<std::string> host_directories)
    : impl_(std::make_unique<Impl>(prefix, host_directories)) {}
WindowsRuntime::~WindowsRuntime() = default;
WindowsRuntimeDiagnostics WindowsRuntime::diagnostics() const { return impl_->diagnostics; }

} // namespace reamier::host

