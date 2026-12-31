// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "font_catalog_policy.hpp"
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <set>
#include <string>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreText/CoreText.h>
#else
#include <dlfcn.h>
#endif

namespace reamier::fonts {
using Names=std::set<std::string>;

#ifdef _WIN32
// Enumerate the same GDI family names that gfx.setfont can select.
inline int CALLBACK add_family(const LOGFONTW* font,const TEXTMETRICW*,DWORD,LPARAM data) noexcept {
    char name[4*LF_FACESIZE];
    if (WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,font->lfFaceName,-1,
                            name,sizeof(name),nullptr,nullptr)>1) {
        try { reinterpret_cast<Names*>(data)->insert(name); }
        catch (...) { return 0; }
    }
    return 1;
}
inline Names scan_system() {
    Names names;
    if (auto dc=CreateCompatibleDC(nullptr)) {
        LOGFONTW query{};
        query.lfCharSet=DEFAULT_CHARSET;
        EnumFontFamiliesExW(dc,&query,add_family,reinterpret_cast<LPARAM>(&names),0);
        DeleteDC(dc);
    }
    return names;
}
#elif defined(__APPLE__)
inline Names scan_system() {
    Names names;
    auto list=CTFontManagerCopyAvailableFontFamilyNames();
    if (!list) return names;
    std::unique_ptr<const void,decltype(&CFRelease)> release(list,CFRelease);
    for (CFIndex i=0;i<CFArrayGetCount(list);++i) {
        auto family=static_cast<CFStringRef>(CFArrayGetValueAtIndex(list,i));
        char name[257];
        if (CFStringGetCString(family,name,sizeof(name),kCFStringEncodingUTF8)) names.insert(name);
    }
    return names;
}
#else
// Fontconfig's public libfontconfig.so.1 ABI. Resolve lazily so a missing
// installation leaves the manual field usable and cannot prevent plugin load.
inline Names scan_system() {
    Names names;
    struct Config;
    struct Pattern;
    struct FontSet { int count,capacity; Pattern** entries; };
    auto close=[](void* handle) { dlclose(handle); };
    std::unique_ptr<void,decltype(close)> lib(dlopen("libfontconfig.so.1",RTLD_LAZY|RTLD_LOCAL),close);
    if (!lib) return names;
    auto load=reinterpret_cast<Config*(*)()>(dlsym(lib.get(),"FcInitLoadConfigAndFonts"));
    auto destroy=reinterpret_cast<void(*)(Config*)>(dlsym(lib.get(),"FcConfigDestroy"));
    auto fonts=reinterpret_cast<FontSet*(*)(Config*,int)>(dlsym(lib.get(),"FcConfigGetFonts"));
    auto get=reinterpret_cast<int(*)(const Pattern*,const char*,int,unsigned char**)>(
        dlsym(lib.get(),"FcPatternGetString"));
    if (!load || !destroy || !fonts || !get) return names;
    // Use a private snapshot. Never reset the host's shared Fontconfig state.
    std::unique_ptr<Config,decltype(destroy)> config(load(),destroy);
    auto set=config ? fonts(config.get(),0 /* FcSetSystem */) : nullptr;
    if (!set) return names;
    for (int i=0;i<set->count;++i) {
        unsigned char* value=nullptr;
        for (int j=0;get(set->entries[i],"family",j,&value)==0 && value;++j)
            names.emplace(reinterpret_cast<const char*>(value));
    }
    return names;
}
#endif

inline std::string encode(const Names& names) {
    std::string data="1\n";
    for (const auto& s:names) {
        if (s.empty() || s.size()>256 || s.front()=='@' || s.find_first_of("\t\r\n")!=s.npos ||
            s.find('\0')!=s.npos) continue;
        data+=s;
        data+='\n';
    }
    return data.size()>2 ? data : "";
}

// All calls are made by the REAPER main thread. The worker owns no REAPER
// objects and never takes a lock shared with playback or composition work.
// Wire format: "" while pending, "!" unavailable, "1\n" + one name per line.
class Catalog {
    std::future<std::string> pending_;
    std::string committed_;
public:
    template<class Scanner>
    const char* read(bool refresh,Scanner scan) noexcept {
        const bool cached=!committed_.empty();
        try {
            if (start_scan(cached,pending_.valid(),refresh)) {
                pending_=std::async(std::launch::async,[scan]{return encode(scan());});
                return "";
            }
            if (pending_.valid()) {
                if (pending_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return "";
                auto result=pending_.get();
                if (replace(cached,!result.empty())) committed_=result.empty() ? "!" : std::move(result);
            }
        } catch (...) {
            if (!cached) committed_="!";
        }
        return committed_.c_str();
    }
    void shutdown() noexcept {
        if (pending_.valid()) {
            try { pending_.get(); } catch (...) {}
        }
        committed_.clear();
    }
};

inline Catalog& catalog() { static Catalog value; return value; }
inline void shutdown() { catalog().shutdown(); }
inline const char* families(int refresh) { return catalog().read(refresh!=0,scan_system); }
inline void* vararg(void** args,int count) {
    if (count!=1 || !args) return nullptr;
    return const_cast<char*>(families(args[0]!=nullptr));
}
}
