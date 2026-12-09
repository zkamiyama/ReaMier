// SPDX-License-Identifier: Unlicense

#include "reamier/renderer.hpp"
#include "windows_runtime.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace {
namespace fs = std::filesystem;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

std::string environment(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}

void decode_from_private_runtime(const fs::path& root, const fs::path& fixture) {
    const auto repository_before = environment("MLT_REPOSITORY");
    const auto data_before = environment("MLT_DATA");
    {
        reamier::host::WindowsRuntime runtime(root.u8string());
        reamier::Renderer renderer;
        reamier::Scene scene;
        scene.width = scene.height = 16;
        scene.frame_rate = reamier::Rational(25);
        reamier::MediaAsset asset;
        asset.id = "private-source";
        asset.path = fixture.u8string();
        asset.width = asset.height = 16;
        asset.frame_rate = scene.frame_rate;
        asset.logical_extent = reamier::TimeRange{0, reamier::Time(2, 25)};
        scene.media.push_back(asset);
        reamier::Clip clip;
        clip.id = "clip";
        clip.take_id = "take";
        clip.participant_id = "participant";
        clip.source_id = asset.id;
        clip.range = *asset.logical_extent;
        reamier::VideoTrack track;
        track.id = "video";
        track.clips.push_back(clip);
        scene.tracks.push_back(track);
        for (int index = 0; index < 2; ++index) {
            const auto frame = renderer.render_frame(scene, index);
            require(frame.width == 16 && frame.height == 16 && frame.rgba.size() == 16 * 16 * 4,
                    "Private runtime decoded unexpected dimensions");
            for (std::size_t pixel = 0; pixel < frame.rgba.size(); pixel += 4) {
                require(frame.rgba[pixel] == (index == 0 ? 255 : 0)
                            && frame.rgba[pixel + 1] == 0
                            && frame.rgba[pixel + 2] == (index == 0 ? 0 : 128)
                            && frame.rgba[pixel + 3] == (index == 0 ? 255 : 128),
                        "Private runtime did not decode the independent RGBA expectation");
            }
        }
    }
    require(environment("MLT_REPOSITORY") == repository_before && environment("MLT_DATA") == data_before,
            "Runtime did not restore the original MLT environment");
}

void reject_conflicting_core(const fs::path& root) {
    const auto conflict = root.parent_path().parent_path().parent_path() / "other-runtime";
    fs::create_directories(conflict);
    const auto dll = conflict / "mlt-7.dll";
    fs::copy_file(root / "bin" / "mlt-7.dll", dll);
    // Load a valid copy from a different physical location in this child only.
    // The helper may find its own dependencies, but not through PATH.
    const auto cookie = AddDllDirectory((root / "bin").c_str());
    require(cookie != nullptr, "Cannot register dependencies for conflict fixture");
    const auto loaded = LoadLibraryExW(dll.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!loaded) {
        RemoveDllDirectory(cookie);
        throw std::runtime_error("Cannot preload the valid conflicting MLT fixture");
    }
    bool rejected = false;
    try {
        reamier::host::WindowsRuntime runtime(root.u8string());
    } catch (const std::exception& error) {
        rejected = std::string(error.what()).find("conflicting runtime DLL") != std::string::npos;
    }
    const bool still_loaded = GetModuleHandleW(L"mlt-7.dll") == loaded;
    FreeLibrary(loaded);
    RemoveDllDirectory(cookie);
    require(rejected, "A different preloaded MLT DLL was not rejected explicitly");
    require(still_loaded, "Failed initialization unloaded another component's DLL");
}
} // namespace
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    try {
        if (argc != 3) throw std::runtime_error("usage: windows_runtime_tests MODE NORMALIZED_FIXTURE");
        require(GetModuleHandleW(L"mlt-7.dll") == nullptr,
                "MLT loaded before private runtime initialization; /DELAYLOAD is missing");
        const auto root = fs::u8path(reamier::host::WindowsRuntime::bundled_root(GetModuleHandleW(nullptr)));
        const std::string mode = argv[1];
        if (mode == "decode") decode_from_private_runtime(root, fs::u8path(argv[2]));
        else if (mode == "conflict") reject_conflicting_core(root);
        else throw std::runtime_error("Unknown private runtime test mode");
        std::cout << "Windows private runtime " << mode << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Windows runtime test failed: " << error.what() << '\n';
        return 1;
    }
#else
    (void) argc;
    (void) argv;
    std::cerr << "This test requires native Windows\n";
    return 77;
#endif
}
