// SPDX-License-Identifier: GPL-3.0-or-later
#include "font_catalog.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace reamier::fonts;
using namespace std::chrono_literals;

static void check(bool ok) {
    if (!ok) throw std::runtime_error("Font catalog invariant failed");
}

template<class Poll>
static std::string wait_for(Poll poll) {
    for (int n=0;n<5000;++n) {
        std::string s=poll();
        if (!s.empty()) return s;
        std::this_thread::sleep_for(2ms);
    }
    throw std::runtime_error("Font scan did not finish");
}

int main() {
    Catalog catalog;
    std::promise<void> release;
    auto gate=release.get_future().share();
    std::atomic<int> calls{0};
    auto scan=[&] {
        ++calls;
        if (gate.wait_for(5s)!=std::future_status::ready) throw std::runtime_error("Blocked caller");
        return Names{"", "A", "B", "@A", "A\nBad", "Tab\tBad", std::string(257,'x')};
    };
    auto poll=[&] { return catalog.read(false,scan); };
    check(std::string(poll()).empty());
    for (int i=0;i<20;++i) check(std::string(catalog.read(true,scan)).empty());
    release.set_value();
    const std::string first=wait_for(poll);
    check(first=="1\nA\nB\n" && calls==1);
    check(poll()==first && calls==1);
    auto fail=[]()->Names { throw std::runtime_error("Unavailable"); };
    check(std::string(catalog.read(true,fail)).empty());
    check(wait_for(poll)==first && calls==1);
    check(std::string(catalog.read(true,[]{ return Names{"C"}; })).empty());
    check(wait_for(poll)=="1\nC\n");
    catalog.shutdown();
    check(std::string(catalog.read(false,fail)).empty());
    check(wait_for(poll)=="!" && calls==1);
    check(std::string(catalog.read(true,scan)).empty());
    catalog.shutdown(); // Must wait for the in-flight task before unloading.
    check(calls==2);

    check(vararg(nullptr,0)==nullptr);
    void* args[]={nullptr};
    const std::string list=wait_for([&]{return static_cast<const char*>(vararg(args,1));});
    check(list=="!" || (list.find("1\n")==0 && list.size()>3 && list.back()=='\n'));
    check(list==families(0));
    shutdown();
    std::cout<<"Font catalog checked, "<<list.size()<<" bytes from the system\n";
}
