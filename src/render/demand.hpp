// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "reamier/model.hpp"
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <stdexcept>
namespace reamier::detail {
struct Region {
    int x,y,right,bottom;
    bool contains(Region q) const {
        return covers_demand(x,right,q.x,q.right) && covers_demand(y,bottom,q.y,q.bottom);
    }
};
// Lifetime is one immutable scene evaluation (including a paired render).
// A key identifies the output after exactly prefix enabled or bypassed stages.
using DemandKey=std::tuple<std::string,std::size_t,Time,int,int,int,int,int,int,int,int>;
template<class T> class DemandGraph {
    struct Entry { Region bounds; std::shared_ptr<const T> data; std::size_t bytes; };
    std::map<DemandKey,Entry> ready;
    std::set<DemandKey> running;
    std::size_t used=0,requests=0;
public:
    template<class Compute>
    std::shared_ptr<const T> pull(const DemandKey& key,Region wanted,Region actual,
                                 std::size_t bytes,std::size_t limit,Compute compute) {
        if(!actual.contains(wanted)) throw std::invalid_argument("Invalid render region");
        auto it=ready.find(key);
        if(it!=ready.end() && it->second.bounds.contains(wanted)) return it->second.data;
        if(++requests>16384 || running.size()>=64 || !running.insert(key).second)
            throw std::runtime_error("Cyclic or excessive render dependencies");
        struct Guard { std::set<DemandKey>& keys; const DemandKey& k; ~Guard(){keys.erase(k);} } guard{running,key};
        auto value=std::make_shared<const T>(compute());
        if(bytes && bytes<=limit && used<=limit-bytes && ready.size()<512) {
            if(ready.emplace(key,Entry{actual,value,bytes}).second) used+=bytes;
        }
        return value;
    }
};
}
