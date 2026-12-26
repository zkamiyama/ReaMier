// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_requests.hpp"
#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string_view>
using namespace rv::requests;
using namespace std::chrono_literals;
template<class Predicate> void await(Predicate predicate) {
    const auto until=std::chrono::steady_clock::now()+3s;
    while(!predicate()) {
        if(std::chrono::steady_clock::now()>=until) throw std::runtime_error("Worker did not complete deterministic fixture");
        std::this_thread::yield();
    }
}
int main(int argc,char** argv){
    if(argc==2 && std::string_view(argv[1])=="--oracle"){
        Count a,b,r,w,l,c,d,p,q,expected,fast,renew,count=0;
        while(std::cin>>a>>b>>r>>w>>l>>c>>d>>p>>q>>expected>>fast>>renew){
            Stamp req{a,r,d,bool(p)};
            if(fast_present(req,bool(q))!=bool(fast) || needs_renewal(req,l,c)!=bool(renew))
                throw std::runtime_error("Playback dispatch disagrees with Lean");
            if(admissible({a,r,d,bool(p)},{b,w,0,bool(q)},l,c)!=bool(expected))
                throw std::runtime_error("Viewer request disagrees with the Lean acceptance oracle");
            ++count;
        }
        if(count!=3888) throw std::runtime_error("Viewer request oracle case count mismatch");
        std::cout<<count<<" Viewer request acceptance cases, 0 differences\n";
    }
    Admission gate;
    Stamp a{gate.epoch(),1,0,false};
    std::promise<void> entered, unblock;
    auto started=entered.get_future(), release=unblock.get_future();
    struct Answer { Stamp request; bool painted; std::thread::id thread; };
    try {
        Worker<Stamp,Answer> worker([&](Stamp request){
            if(request.id==1){entered.set_value();if(release.wait_for(3s)!=std::future_status::ready) return Answer{request,false,{}};}
            return Answer{request,gate.commit(request,11),std::this_thread::get_id()};
        });
        std::optional<Stamp> replaced;
        await([&]{return worker.try_submit(Stamp(a),replaced);});
        if(started.wait_for(3s)!=std::future_status::ready) throw std::runtime_error("A did not reach barrier");
        gate.invalidate();const auto new_epoch=gate.epoch();
        for(Count i=2;i<=512;++i){
            await([&]{return worker.try_submit(Stamp{new_epoch,i,0,false},replaced);});
            if(i>2 && (!replaced || replaced->id!=i-1)) throw std::runtime_error("Queue is not latest-only");
        }
        unblock.set_value();
        std::optional<Answer> first,last;
        await([&]{return bool(first=worker.try_take());});
        await([&]{return bool(last=worker.try_take());});
        if(first->request.id!=1 || first->painted || last->request.id!=512 || !last->painted ||
            first->thread!=last->thread || first->thread==std::this_thread::get_id())
            throw std::runtime_error("Stale A reached presentation, B was lost, or worker was recreated");
        if(worker.try_take()) throw std::runtime_error("Replaced requests unexpectedly ran");
        await([&]{worker.try_close();return worker.exited();});
    } catch(...) {try{unblock.set_value();}catch(...){}throw;}
    constexpr Stamp scrub{9,6,0,false}, old{9,3,200,true}, playing{9,4,250,true};
    static_assert(!admissible(Stamp{9,5,0,false},scrub,0,0));
    static_assert(admissible(scrub,scrub,5,0));
    static_assert(admissible(old,playing,2,200));
    static_assert(!admissible(old,playing,2,201));
    static_assert(!admissible(old,playing,3,200));
    static_assert(!admissible(old,scrub,2,200));
    std::cout<<"persistent Viewer worker, replaced waiting queue, stale native admission and deadline passed\n";
}
