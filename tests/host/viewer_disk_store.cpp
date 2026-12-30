// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_disk_store.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace rv::disk;
namespace {
struct Sandbox {
    fs::path dir;
    Sandbox() {
        const auto id=std::chrono::steady_clock::now().time_since_epoch().count();
        auto tmp=fs::temp_directory_path()/("reamier-disk-test-"+std::to_string(id));
        if(!fs::create_directory(tmp))throw std::runtime_error("test directory");
        dir=tmp;
    }
    ~Sandbox(){std::error_code ec;fs::remove_all(dir,ec);}
};
void check(bool ok,const char* message) {
    if(!ok)throw std::runtime_error(message);
}
auto records(const fs::path& dir) {
    std::vector<fs::path> files;
    for(const auto& entry:fs::directory_iterator(dir))
        if(entry.path().extension()==".rgba")files.push_back(entry.path());
    return files;
}
}
int main() {
    Sandbox tmp;
    const auto dir=tmp.dir/"viewer";
    const std::string a(64,'a'),b(64,'b');
    constexpr std::uint64_t bytes=1024*1024,budget=3*bytes;
    std::vector<unsigned char> image(bytes,117),other(bytes,39),out(bytes);
    const auto idle=[] {return true;};
    std::int64_t after=-1;
    {
        Store store;
        check(!store.open(dir,a,0,bytes,idle) && !fs::exists(dir),"disabled creates no files");
        check(!store.open(dir,"../bad-key",budget,bytes,idle),"unsafe key");
        check(store.open(dir,a,budget,bytes,idle),"create cache");
        check(!store.save(-1,1,image.data(),idle) && !store.save(1,1,image.data(),idle),"bad range");
        check(!store.save(2,1000000000001LL,image.data(),idle),"out of range");
        Store peer;
        int attempts=0;
        bool refused=false;
        auto compete=[&] {
            if(++attempts==3)refused=!peer.open(dir,a,budget,bytes,idle);
            return true;
        };
        check(store.save(2,6,image.data(),compete) && refused,"busy writer does not block peer");
        check(store.save(6,7,other.data(),idle),"write spans");
        check(store.spans()==Spans{{2,7}},"adjacent ranges");
        const auto alternate=tmp.dir/"other"/"ViewerCache";
        check(store.open(alternate,a,budget,bytes,idle) && store.spans().empty() &&
              !store.load(3,out.data(),after,idle),"old ranges survived folder change");
        check(store.open(dir,a,budget,bytes,idle) && store.spans()==Spans{{2,7}},"prior folder retained");
        check(!store.load(7,out.data(),after,idle) && after==-1,"half-open end");
        check(store.load(3,out.data(),after,idle) && out==image && after==6,"static interior");
    }
    {
        constexpr std::uint64_t reserve=128ull<<20;
        check(!space_for_write(std::uintmax_t(-1),bytes) && !space_for_write(0,bytes) &&
              !space_for_write(reserve+bytes-1,bytes) && space_for_write(reserve+bytes,bytes),
              "unknown, exhausted and boundary free-space readings");
        Store tail;
        const auto otherDir=tmp.dir/"tail";
        check(tail.open(otherDir,a,budget,bytes,idle) && tail.spare(),"empty namespace");
        check(tail.save(0,30,image.data(),idle) && tail.save(30,31,other.data(),idle) &&
              !tail.spare(),"full active key stops speculative disk-only renders");
        check(tail.open(otherDir,b,budget,bytes,idle) && tail.spare(),"stale key must not block a new tail");
        check(tail.save(0,1,image.data(),idle) && tail.spare(),"mixed keys still admit an active frame");
        check(tail.save(1,2,image.data(),idle) && !tail.spare() && records(otherDir).size()==2 &&
              tail.spans()==Spans{{0,2}},"replace stale key within global limit");
    }
    std::ofstream(dir/"keep.txt")<<"unrelated";
    Store restarted,second;
    check(restarted.open(dir,a,budget,bytes,idle) && restarted.spans()==Spans{{2,7}},"restart inventory");
    check(restarted.load(2,out.data(),after,idle) && out==image && after==6,"restart pixels");
    check(second.open(dir,b,budget,bytes,idle) && second.spans().empty(),"key isolation");
    check(!second.load(2,out.data(),after,idle),"changed image key");
    check(second.save(2,3,other.data(),idle),"second namespace");
    check(restarted.open(dir,a,budget,bytes,idle) && restarted.spans()==Spans{{2,6}},"cross-key LRU");
    check(records(dir).size()==2,"bounded across instances");
    check(restarted.open(dir,a,bytes+4096,bytes,idle) && records(dir).size()==1,"shrink budget");
    check(fs::exists(dir/"keep.txt"),"unrelated file retained");
    check(second.open(dir,b,budget,bytes,idle) && second.load(2,out.data(),after,idle) &&
          out==other && after==3,"most recent survives");
    int calls=0;
    check(!second.save(8,9,image.data(),[&]{return ++calls<5;}),"cancel write");
    check(records(dir).size()==1 && second.spans()==Spans{{2,3}},"no partial record");
    calls=0;
    after=-1;
    check(!second.load(2,out.data(),after,[&]{return ++calls<5;}) && after==-1,"cancel read");
    check(second.load(2,out.data(),after,idle) && out==other,"cancellation preserves entry");
    auto path=records(dir).front();
    {
        std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);
        f.seekp(bytes/2);f.put('x');
    }
    check(!second.load(2,out.data(),after,idle) && second.spans().empty(),"reject corrupt pixels");
    check(second.save(2,4,image.data(),idle),"repair failed frame");
    path=records(dir).front();
    {
        std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);
        f.put('X');
    }
    check(second.open(dir,b,budget,bytes,idle) && second.spans().empty(),"reject corrupted header");
    check(second.save(2,4,image.data(),idle),"replace corrupt header");
    path=records(dir).front();
    fs::resize_file(path,12);
    check(!second.load(2,out.data(),after,idle) && second.spans().empty(),"reject truncation");
    check(second.save(2,3,image.data(),idle),"repair truncation");
    path=records(dir).front();
    auto name=path.filename().string();
    auto offset=name.find(b);
    check(offset!=std::string::npos,"canonical key");
    name.replace(offset,b.size(),a);
    fs::rename(path,dir/name);
    check(restarted.open(dir,a,budget,bytes,idle) && restarted.spans().empty() && !restarted.load(2,out.data(),after,idle),
          "renamed frame rejected");
    check(restarted.save(3,4,other.data(),idle),"new frame");
    for(const auto& file:records(dir))fs::remove(file);
    check(restarted.open(dir,a,budget,bytes,idle) && restarted.spans().empty(),"external deletion");
    check(restarted.save(1,2,other.data(),idle),"same key after deletion");
    check(!restarted.open(dir,a,0,bytes,idle) && restarted.spans().empty(),"off clears visibility");
#ifndef _WIN32
    path=records(dir).front();
    fs::remove(path);
    fs::create_symlink(dir/"keep.txt",path);
    check(restarted.open(dir,a,budget,bytes,idle) && restarted.spans().empty() &&
          !restarted.load(1,out.data(),after,idle),"ignore symlink");
    check(fs::is_symlink(path) && fs::file_size(dir/"keep.txt")==9,"never follow symlink");
    const auto actual=tmp.dir/"actual";
    fs::rename(dir,actual);
    fs::create_directory_symlink(actual,dir);
    check(!restarted.save(9,10,image.data(),idle),"reject replaced directory");
#endif
    std::cout<<"Viewer disk restart, key, integrity, cancellation, LRU and deletion passed\n";
}
