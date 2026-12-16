// SPDX-License-Identifier: Unlicense
#pragma once
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace reamier::host {
// Empty owner denotes the Root timeline. Multiple instances share a single edge.
class CompositionGraph {
    using Ids = std::set<std::string>;
    std::map<std::string,Ids> edges;
    int height(const std::string& id, int depth, std::map<std::string,int>& memo) const {
        if (depth>32) return -1;
        auto [entry,fresh]=memo.emplace(id,-1);
        if (!fresh) return entry->second;
        int result=0;
        auto it=edges.find(id);
        if (it!=edges.end()) for (const auto& child : it->second) {
            if (child.empty()) return -1;
            int below=height(child,depth+1,memo);
            if (below<0 || below>=32) return -1;
            result=std::max(result,below+1);
        }
        return entry->second=result;
    }
public:
    void link(const std::string& owner,const std::string& source) { edges[owner].insert(source); }
    void replace(const std::string& owner,const Ids& targets) { edges[owner]=targets; }
    Ids descendants(const std::string& owner) const {
        Ids found;
        std::vector<std::string> pending{owner};
        while (!pending.empty()) {
            auto it=edges.find(pending.back());
            pending.pop_back();
            if (it!=edges.end()) for (const auto& child : it->second)
                if (found.insert(child).second) pending.push_back(child);
        }
        return found;
    }
    bool valid() const {
        std::map<std::string,int> memo;
        for (const auto& edge : edges) if (height(edge.first,0,memo)<0) return false;
        return true;
    }
    bool can_insert(const std::string& owner,const std::string& source) const {
        auto proposed=*this;
        proposed.link(owner,source);
        return !source.empty() && proposed.valid();
    }
};
}
