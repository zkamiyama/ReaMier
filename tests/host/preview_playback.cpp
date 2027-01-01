// SPDX-License-Identifier: GPL-3.0-or-later
#include "preview_playback.hpp"
#include <atomic>
#include <cassert>
#include <thread>
int main(){
    using namespace reamier::host;
    PreviewPlayback a,b;
    assert(a.position(9.125)==9.125);
    a.publish({250,1,9,10});
    assert(a.position(9.125)==9.875 && a.position(9.125,true)==9.125);
    assert(b.position(9.125)==9.125);
    a.publish({-250,2,0,0});
    assert(a.position(9.125)==9.625);
    a.publish({});
    assert(a.position(9.125)==9.125);
    PreviewTiming timing;
    std::uint64_t ticket=0;
    a.publish({0,1,0,0});
    assert(a.read(timing,ticket) && ticket && a.current(ticket));
    const auto old=ticket;
    a.publish({0,1,0,0});
    assert(a.current(old));
    a.publish({0,1,0,0,true});
    assert(!a.current(old) && a.read(timing,ticket) && timing.suspended);
    a.publish({0,1,0,0});
    assert(!a.current(old) && !a.current(ticket));
    a.publish({});
    assert(!a.current(old) && !a.current(ticket));
    assert(!PreviewPlayback::stable(1,1) && !PreviewPlayback::stable(2,4));
    // Readers see a complete setting or the unmodified host time.
    std::atomic<bool> start{false};
    std::thread ui([&]{
        while(!start.load())std::this_thread::yield();
        for(int i=0;i<100000;++i) {
            a.publish({250,1,9,10});
            a.publish({-250,2,0,0});
        }
    });
    start=true;
    for(int i=0;i<100000;++i){
        auto t=a.position(9.125);
        assert(t==9.125 || t==9.875 || t==9.625);
    }
    ui.join();
    a.publish({});
    assert(a.position(9.125)==9.125);
}
