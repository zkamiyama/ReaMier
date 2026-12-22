// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_chrome.hpp"
#include "viewer_icons_generated.hpp"
#include <array>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace rv::icons {
inline constexpr int maxSize=data::high;
using Mask=std::vector<std::uint8_t>;
using Tile=std::array<unsigned,maxSize*maxSize>;
static_assert(int(chrome::Icon::more)==data::count,"Generated Viewer icon order");
static_assert(std::size(data::offsets)==std::size_t(data::count*(data::high-data::low+1)+1),
              "The atlas has one indexed run for every size");

// Called only on the UI thread. The opaque painted tile can change theme or
// state independently; the 8-bit masks have no baked colors.
class Cache {
    static constexpr int sizes=data::high-data::low+1;
    std::array<Mask,data::count*sizes> masks;
public:
    const Mask& get(chrome::Icon id,int size){
        const int first=int(id)-1;
        if(first<0 || first>=data::count || size<data::low || size>data::high)
            throw std::out_of_range("Viewer SVG icon outside generated atlas");
        const auto index=std::size_t(first*sizes+size-data::low);
        auto& result=masks[index];
        if(result.empty()){
            const auto begin=data::offsets[index],end=data::offsets[index+1];
            Mask decoded;
            decoded.reserve(std::size_t(size)*size);
            for(auto i=begin;i<end;i+=2)
                decoded.insert(decoded.end(),data::bytes[i],data::bytes[i+1]);
            if(decoded.size()!=std::size_t(size)*size)
                throw std::logic_error("Invalid build-time Viewer SVG mask");
            result=std::move(decoded);
        }
        return result;
    }
};

inline void composite(Tile& tile,const Mask& mask,unsigned ink,unsigned base){
    for(std::size_t i=0;i<mask.size();++i)
        tile[i]=chrome::blend(ink,base,mask[i]);
}
}
