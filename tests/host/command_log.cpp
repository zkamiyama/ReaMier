#include "command_log.hpp"
#include "viewer_decode_trace.hpp"
#include <cassert>
#include <sstream>
#include <thread>
#include <vector>
#include <iostream>
using namespace reamier::host::command_log;
int main() {
    using namespace rv::decode_trace;
    Work request;
    request.add(18,19,45,50); // Failed direct surface performed decode work.
    request.add(19,22,50,50); // CPU fallback is still part of this request.
    assert(request.cpu==4 && request.gpu==5);
    Work next;
    next.add(22,22,50,50); // cached frame or gap; same renderer lifetime
    assert(next.cpu==0 && next.gpu==0);
    next.add(22,1,50,0); // reset never replays historical counts
    assert(next.cpu==0 && next.gpu==0);
    assert(!attributable(false,true,true) && !attributable(true,false,false) &&
           attributable(true,true,false) && attributable(true,false,true));
    Journal j;
    assert(j.read(0).empty());
    assert(row_count(0,99,96)==0 && row_count(97,0,96)==96 && row_count(20,10,96)==10);
    j.emit(Level::info,"media","queued","#4 H264");
    j.emit(Level::error,"media","failed",std::string(1000,'a'));
    auto lines=j.read(0);
    assert(lines.find("1\t") == 0 && lines.find("\tinfo\tmedia\tqueued\t#4 H264\n")!=std::string::npos);
    assert(lines.find(std::string(175,'a'))==std::string::npos);
    assert(j.read(1).find("2\t")==0 && j.read(2).empty());
    assert(j.read(-99)==lines);
    j.emit(Level::trace,"test\tspoof","newline\r\nspoof","C:\\Users\\user@private.example /tmp/file");
    lines=j.read(2);
    assert(lines.find('\n')==lines.size()-1 && lines.find("/tmp")==std::string::npos &&
           lines.find("Users")==std::string::npos && lines.find("@")==std::string::npos);
    for(int i=0;i<500;++i) j.emit(Level::info,"test","iteration",std::to_string(i));
    const auto start=j.read(0);
    assert(start.find("120\t")==0);
    assert(std::count(start.begin(),start.end(),'\n')==batch_capacity);
    const auto tail=j.read(500);
    assert(std::count(tail.begin(),tail.end(),'\n')==3);
    std::vector<std::thread> threads;
    for(int i=0;i<4;++i) threads.emplace_back([&]{
        for(int n=0;n<10000;++n) j.emit(Level::trace,"test","contention");
    });
    for(auto& t:threads)t.join();
    auto last=0,rows=0;
    for(int batch=0;batch<5;++batch) {
        std::istringstream in(j.read(last));
        std::string line;
        while(std::getline(in,line)){
            const auto seq=std::stoi(line);
            assert(seq>last);last=seq;++rows;
        }
    }
    assert(rows<=capacity && rows>=batch_capacity && j.read(last).empty());
    if(1) {
        int n,a,b,target;
        while(std::cin>>n>>a>>b>>target) assert(row_count(n,a,b)==target);
    }
    std::cout<<"Command Log: bounded retention/read, sanitization, ordering, concurrent producers, Lean routing passed\n";
}
