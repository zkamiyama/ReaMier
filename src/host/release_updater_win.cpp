// SPDX-License-Identifier: GPL-3.0-or-later
#include "release_updater_win.hpp"
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <atomic>
#include <chrono>
#include <future>
#include <utility>
#include <vector>

namespace reamier::update {
namespace {
using Path=std::filesystem::path;
struct Net {
    HINTERNET h{};
    explicit Net(HINTERNET v):h(v) { if(!h) throw std::runtime_error("Cannot open a verified HTTPS request."); }
    Net(const Net&)=delete;
    ~Net(){ WinHttpCloseHandle(h); }
};
struct File {
    HANDLE h=INVALID_HANDLE_VALUE;
    explicit File(HANDLE v):h(v) { if(h==INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot open the installer file."); }
    File(File&& v) noexcept:h(std::exchange(v.h,INVALID_HANDLE_VALUE)) {}
    File(const File&)=delete;
    ~File(){ if(h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
};
void require(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
void check_stop(const std::atomic<bool>& stop) {
    require(!stop,"Update cancelled.");
}
std::wstring widen(std::string_view s){ return {s.begin(),s.end()}; }
template<class Sink>
void fetch(std::string url,bool asset,const std::atomic<bool>& stop,Sink sink) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(10);
    Net session(WinHttpOpen(L"ReaMier update check",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                            WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    require(WinHttpSetTimeouts(session.h,5000,5000,5000,5000)!=FALSE,"Cannot set HTTPS timeouts.");
    for(unsigned hops=0;hops<=4;++hops) {
        check_stop(stop);
        const auto address=https(url);
        require(address && (hops>0 ? asset&&download_redirect(url)
           : asset ? address->host=="github.com" : url==latest_api),"Rejected an unexpected update URL.");
        const auto host=widen(address->host);
        const auto target=widen(address->target);
        Net connection(WinHttpConnect(session.h,host.c_str(),INTERNET_DEFAULT_HTTPS_PORT,0));
        Net request(WinHttpOpenRequest(connection.h,L"GET",target.c_str(),nullptr,WINHTTP_NO_REFERER,
                        WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_ESCAPE_DISABLE));
        DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        DWORD disabled=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
        require(WinHttpSetOption(request.h,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects))!=FALSE &&
                WinHttpSetOption(request.h,WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof(disabled))!=FALSE,
                "Cannot apply HTTPS update policy.");
        const auto headers=asset?WINHTTP_NO_ADDITIONAL_HEADERS:L"Accept: application/vnd.github+json\r\n";
        require(WinHttpSendRequest(request.h,headers,headers?DWORD(-1):0,WINHTTP_NO_REQUEST_DATA,0,0,0)!=FALSE &&
                WinHttpReceiveResponse(request.h,nullptr)!=FALSE,
                "GitHub HTTPS request failed. No installer was started.");
        DWORD status=0,n=sizeof(status);
        require(WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                       WINHTTP_HEADER_NAME_BY_INDEX,&status,&n,WINHTTP_NO_HEADER_INDEX)!=FALSE,
                       "GitHub did not provide an HTTP status.");
        if(status==301 || status==302 || status==303 || status==307 || status==308) {
            require(asset && hops<4,"Unexpected release redirect.");
            wchar_t location[8193]{};
            n=sizeof(location);
            require(WinHttpQueryHeaders(request.h,WINHTTP_QUERY_LOCATION,WINHTTP_HEADER_NAME_BY_INDEX,
                         location,&n,WINHTTP_NO_HEADER_INDEX)!=FALSE && n/sizeof(wchar_t)<8193,
                         "Invalid installer redirect.");
            url.clear();
            for(std::size_t i=0;location[i];++i) {
                require(location[i]<128,"Invalid installer redirect.");
                url.push_back(static_cast<char>(location[i]));
            }
            require(download_redirect(url),"Installer redirect left the official GitHub asset hosts.");
            continue;
        }
        require(status==200,"GitHub release request was not successful.");
        std::vector<char> chunk(64*1024);
        for(;;) {
            check_stop(stop);
            require(std::chrono::steady_clock::now()<deadline,"Update request timed out.");
            DWORD got=0;
            require(WinHttpReadData(request.h,chunk.data(),DWORD(chunk.size()),&got)!=FALSE,"Update download was interrupted.");
            if(!got) return;
            sink(chunk.data(),got);
        }
    }
    throw std::runtime_error("Too many installer redirects.");
}
struct Algorithm {
    BCRYPT_ALG_HANDLE h{};
    ~Algorithm(){ if(h) BCryptCloseAlgorithmProvider(h,0); }
};
struct Hash {
    BCRYPT_HASH_HANDLE h{};
    ~Hash(){ if(h) BCryptDestroyHash(h); }
};
File checked_file(const Path& path,const Digest& expected,std::uint64_t length,const std::atomic<bool>& stop) {
    // Keep this handle until CreateProcess opens the image: disallow writes and deletion.
    File input(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                           FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    require(GetFileInformationByHandle(input.h,&info) && !(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
            && ((std::uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow)==length,
            "Installer size does not match the official release.");
    Algorithm algorithm;
    require(BCryptOpenAlgorithmProvider(&algorithm.h,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0,
            "Windows could not initialize SHA-256.");
    DWORD buffer_length=0,used=0;
    require(BCryptGetProperty(algorithm.h,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&buffer_length),
             sizeof(buffer_length),&used,0)>=0 && buffer_length>0 && buffer_length<=65536,
             "Windows could not allocate SHA-256.");
    std::vector<unsigned char> buffer(buffer_length),data(128*1024);
    Hash hash;
    require(BCryptCreateHash(algorithm.h,&hash.h,buffer.data(),DWORD(buffer.size()),nullptr,0,0)>=0,
            "Windows could not initialize an installer digest.");
    for(;;) {
        check_stop(stop);
        DWORD got=0;
        require(ReadFile(input.h,data.data(),DWORD(data.size()),&got,nullptr)!=FALSE,"Cannot read downloaded installer.");
        if(!got) break;
        require(BCryptHashData(hash.h,data.data(),got,0)>=0,"Cannot hash downloaded installer.");
    }
    Digest actual{};
    require(BCryptFinishHash(hash.h,actual.data(),DWORD(actual.size()),0)>=0 && actual==expected,
            "Installer SHA-256 does not match GitHub. Nothing was launched.");
    return input;
}
struct Download {
    Path dir,file;
    std::optional<File> locked;
    bool launched=false;
    ~Download() {
        locked.reset();
        if(!launched && !dir.empty()) {
            std::error_code ec;
            if(!file.empty()) std::filesystem::remove(file,ec);
            std::filesystem::remove(dir,ec);
        }
    }
};
std::unique_ptr<Download> download(const Offer& offer,const std::atomic<bool>& stop) {
    auto result=std::make_unique<Download>();
    std::array<unsigned char,16> id{};
    require(BCryptGenRandom(nullptr,id.data(),DWORD(id.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0,
            "Cannot reserve a private update directory.");
    std::wstring name=L"ReaMier-update-";
    constexpr auto digits=L"0123456789abcdef";
    for(auto c:id){ name+=digits[c>>4]; name+=digits[c&15]; }
    const auto dir=std::filesystem::temp_directory_path()/name;
    require(dir.is_absolute() && std::filesystem::create_directory(dir),"Cannot reserve a private update directory.");
    result->dir=dir;
    result->file=dir/widen(asset_name);
    std::uint64_t total=0;
    {
        File output(CreateFileW(result->file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        fetch(asset_url(offer.version),true,stop,[&](const char* chunk,DWORD n) {
            require(n<=offer.size-total,"Installer exceeds the official release size.");
            DWORD written=0;
            require(WriteFile(output.h,chunk,n,&written,nullptr)!=FALSE && written==n,"Cannot write update installer.");
            total+=n;
        });
    }
    require(total==offer.size,"Installer download ended early.");
    result->locked.emplace(checked_file(result->file,offer.hash,offer.size,stop));
    return result;
}
std::wstring quote(std::wstring_view s) {
    // Encode a single Windows command-line argument; never run a command shell.
    std::wstring out=L"\"";
    std::size_t backslashes=0;
    for(wchar_t c:s) {
        if(c==L'\\') { ++backslashes; continue; }
        if(c==L'"') out.append(2*backslashes+1,L'\\');
        else out.append(backslashes,L'\\');
        out+=c; backslashes=0;
    }
    out.append(2*backslashes,L'\\');
    return out+L'"';
}
void launch(Download& item,const Path& resource,bool confirmed) {
    require(permit_launch(true,item.locked.has_value(),confirmed),"Installer launch was not confirmed.");
    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    PROCESS_INFORMATION process{};
    auto command=quote(item.file.native())+L" /DIR="+quote(resource.native());
    // lpApplicationName is the exact verified file, not a search path or shell command.
    require(CreateProcessW(item.file.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,item.dir.c_str(),
                           &startup,&process)!=FALSE,"Windows could not start the verified installer.");
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
    item.launched=true;
}
template<class T> bool ready(std::future<T>& f) {
    return f.valid() && f.wait_for(std::chrono::seconds(0))==std::future_status::ready;
}
}
bool verify_local_installer(const Path& path,const Digest& hash,std::uint64_t size) {
    try { std::atomic<bool> stop=false; checked_file(path,hash,size,stop); return true; }
    catch(const std::exception&) { return false; }
}
struct Updater::State {
    std::atomic<bool> cancel=false;
    std::future<std::optional<Offer>> check;
    std::future<std::unique_ptr<Download>> transfer;
    Path resource;
    Version current{},offered{};
    bool dispatching=false;
};
Updater::Updater():state(std::make_unique<State>()){}
Updater::~Updater(){ stop(); }
void Updater::check(const char* current,const char* resource,const Tell& tell) {
    auto& s=*state;
    if(s.dispatching||s.check.valid()||s.transfer.valid()) { tell("A ReaMier update check or download is already in progress."); return; }
    try {
        const auto installed=version(current?current:"",false);
        const auto folder=std::filesystem::u8path(resource?resource:"").lexically_normal();
        require(installed && folder.is_absolute(),"Could not identify the installed version or REAPER resource path.");
        s.resource=folder;
        s.current=*installed;
        s.cancel=false;
        s.check=std::async(std::launch::async,[&s,installed=*installed] {
            std::string json;
            fetch(latest_api,false,s.cancel,[&](const char* bytes,DWORD n) {
                require(n<=max_metadata-json.size(),"GitHub release metadata is too large.");
                json.append(bytes,n);
            });
            return parse_offer(json,installed);
        });
    } catch(const std::exception&) { tell("Could not start the update check. No installer was launched."); }
}
void Updater::poll(const Ask& ask,const Tell& tell) {
    auto& s=*state;
    if(s.dispatching) return;
    s.dispatching=true;
    struct Reset { bool& value; ~Reset(){ value=false; } } reset{s.dispatching};
    try {
        if(ready(s.check)) {
            const auto proposal=s.check.get();
            if(!proposal) { tell("No newer stable ReaMier release was found."); return; }
            const std::string summary="Installed: "+tag_of(s.current)+"\nAvailable: "+tag_of(proposal->version)+
                "\nSource: GitHub / "+repo+"\n\nDownload the Windows installer? Nothing is installed yet.";
            if(!ask(summary)) return;
            s.offered=proposal->version;
            s.transfer=std::async(std::launch::async,[&s,proposal=*proposal] { return download(proposal,s.cancel); });
        }
        if(ready(s.transfer)) {
            auto installer=s.transfer.get();
            const std::string message="GitHub SHA-256 verified for ReaMier "+tag_of(s.offered)+
              " (source: "+repo+"). This does not verify a Windows code-signing certificate.\n\n"
              "Open the installer? Save your projects and close REAPER normally when prompted; this action will not close REAPER.";
            if(ask(message)) launch(*installer,s.resource,true);
        }
    } catch(const nlohmann::json::exception&) {
        tell("The GitHub release metadata could not be verified. No installer was launched.");
    } catch(const std::exception& e) {
        tell(e.what());
    }
}
void Updater::stop() noexcept {
    auto& s=*state;
    s.cancel=true;
    if(s.check.valid()) { try { s.check.get(); } catch(...) {} }
    if(s.transfer.valid()) { try { s.transfer.get(); } catch(...) {} }
}
}
