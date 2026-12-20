// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/render/cpu_rows.hpp"
#include <atomic>
#include <array>
#include <thread>
#include <stdexcept>
using namespace reamier::detail;
int main() {
    auto runtime=row_runtime();
    auto check=[]{
        for(unsigned h:{1u,17u,1081u,2160u}) {
            std::array<std::atomic<unsigned>,2160> hits;
            for(auto& v:hits) v.store(0);
            parallel_rows(1920,h,[&](unsigned begin,unsigned end){
                if(begin>=end || end>h) std::terminate();
                for(auto i=begin;i<end;++i) ++hits[i];
            });
            for(unsigned i=0;i<h;++i) if(hits[i]!=1) std::terminate();
        }
    };
    std::thread other(check);
    for(int i=0;i<40;++i) check();
    other.join();
}
