// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <cstdio>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace reamier::host::storage {
namespace fs=std::filesystem;
inline FILE* open_temporary(const fs::path& parent) {
    if(parent.empty()) return nullptr;
#ifdef _WIN32
    // CREATE_NEW never opens a name owned by somebody else. Long Unicode
    // paths are handled by the same wide Win32 path used by std::filesystem.
    const auto id=GetCurrentProcessId();
    static volatile LONG sequence=0;
    const auto seed=GetTickCount64();
    for(unsigned n=0;n<32;++n) {
        auto path=parent/("RMC-"+std::to_string(id)+"-"+std::to_string(seed)+"-"+
                          std::to_string(InterlockedIncrement(&sequence))+".tmp");
        const auto handle=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,
                                      FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        if(handle==INVALID_HANDLE_VALUE) {
            if(GetLastError()==ERROR_FILE_EXISTS) continue;
            return nullptr;
        }
        const int fd=_open_osfhandle(reinterpret_cast<intptr_t>(handle),_O_BINARY|_O_RDWR);
        if(fd<0){CloseHandle(handle);return nullptr;}
        auto* file=_fdopen(fd,"w+b");
        if(!file) _close(fd);
        return file;
    }
    return nullptr;
#else
    auto name=(parent/"reamier-preview-XXXXXX").native();
    std::vector<char> path(name.begin(),name.end());
    path.push_back(0);
    const int fd=mkstemp(path.data());
    if(fd<0) return nullptr;
    if(unlink(path.data())!=0){close(fd);return nullptr;}
    auto* file=fdopen(fd,"w+b");
    if(!file) close(fd);
    return file;
#endif
}
inline std::string setting(std::string_view value) {
    if(value.size()>4000) throw std::runtime_error("Cache path is too long");
    if(value.empty() || value=="Default" || value=="default") return {};
    for(unsigned char c:value) if(c<32 || c==127)
        throw std::runtime_error("Cache path must be a single absolute directory");
    const auto path=fs::u8path(value);
    if(!path.is_absolute()) throw std::runtime_error("Enter an absolute directory, or Default");
    if(path==path.root_path()) throw std::runtime_error("Choose a cache subfolder, not a drive root");
    std::error_code ec;
    const auto canonical=fs::canonical(path,ec);
    if(ec || canonical.empty() || !fs::is_directory(canonical,ec) || ec)
        throw std::runtime_error("The chosen cache root must be an existing directory");
    if(auto* probe=open_temporary(canonical)) std::fclose(probe);
    else throw std::runtime_error("The chosen cache root is not writable by REAPER");
    return canonical.u8string();
}
inline fs::path child(const fs::path& root,const char* name) {
    const auto path=root/name;
    std::error_code ec;
    const auto link=fs::symlink_status(path,ec);
    if((!ec && fs::exists(link) && !fs::is_directory(link)) ||
       (ec && ec!=std::errc::no_such_file_or_directory))
        throw std::runtime_error(std::string("Cache subfolder is not a real directory: ")+name);
    return path;
}
struct Locations {
    std::string media, preview, feedback, render_error;
};
inline Locations locations(const fs::path& resource,std::string_view render) {
    Locations c;
    c.media=(resource/"ReaMier"/"media").u8string(); // legacy path only, never redirected here
    try {
        const auto chosen=setting(render);
        if(chosen.empty()){
            std::error_code ec;
            c.preview=fs::temp_directory_path(ec).u8string();
            c.feedback=(resource/"ReaMier"/"Feedback").u8string();
            if(ec || c.preview.empty()) throw std::runtime_error("OS temporary directory unavailable");
        }else{
            const auto root=fs::u8path(chosen);
            c.preview=child(root,"Preview").u8string();
            c.feedback=child(root,"Feedback").u8string();
        }
    } catch(const std::exception& error) { c.render_error=error.what(); c.preview.clear(); c.feedback.clear(); }
    return c;
}
}
