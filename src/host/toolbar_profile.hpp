// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "toolbar_install.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#ifdef _WIN32
#include <io.h>
#include <share.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace rm_toolbar {
// Called only by the offline installer and at extension startup, before
// REAPER reads its menus. Never rebuild or reorder a user's menu.
inline int append_preset(const std::filesystem::path& folder,bool automatic=false) {
    namespace fs = std::filesystem;
    const auto root = folder.parent_path().parent_path();
    const auto path = root / "reaper-menu.ini";
    if (!fs::is_regular_file(root / "reaper.ini") || fs::is_symlink(path) ||
        (fs::exists(path) && !fs::is_regular_file(path))) return 2;
    std::ifstream source(folder / "toolbar" / "ReaMier.ReaperMenu", std::ios::binary);
    if(!source || fs::file_size(folder / "toolbar" / "ReaMier.ReaperMenu")>65536)return 2;
    std::string preset{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
    constexpr std::string_view header = "[Floating toolbar 1]";
    if (source.bad() || preset.compare(0, header.size(), header) != 0 ||
        preset.find('[', 1) != preset.npos || rm_toolbar::installed_slot(preset) != 1)
        return 2;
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
    const int slot = free_slot(menu.occupied);
    if (!auto_register(menu.valid,menu.installed!=0,false,true,slot!=0))
        return !menu.valid ? 4 : menu.installed ? 0 : 5;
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
    if(!automatic)std::printf("ReaMier: Floating toolbar %d\n",slot);
    return 0;
}

inline void setup_profile(const std::filesystem::path& root,bool idle) noexcept {
    if(!idle)return;
    try {
        // An explicit installer opt-out must survive an upgrade. A profile
        // installed from a zip normally has no marker at all.
        const auto marker=root/"ReaMier"/"toolbar-setup.txt";
        bool opted_out=false;
        if(std::filesystem::exists(marker)) {
            if(!std::filesystem::is_regular_file(marker) || std::filesystem::file_size(marker)>64)return;
            std::ifstream choice(marker);
            std::string value;
            opted_out=!(choice>>value) || value!="installed";
        }
        if(auto_register(true,false,opted_out,idle,true))
            (void)append_preset(root/"UserPlugins"/"ReaMier",true);
    } catch(const std::exception&) {} // Optional UI cannot block plug-in startup.
}
} // namespace rm_toolbar
