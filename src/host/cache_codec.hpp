// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <zstd.h>
#include <vector>
#include <cstdint>
#include <memory>
#include <stdexcept>
namespace reamier::host {
using Bytes=std::vector<std::uint8_t>;
inline Bytes pack_cache(const Bytes& data,const Bytes* ref=nullptr,std::size_t stride=1){
    if(!stride || data.size()%stride) throw std::invalid_argument("Invalid cache stride");
    Bytes planes;
    if(stride>1){
        planes.resize(data.size());
        for(std::size_t j=0;j<stride;++j)
            for(std::size_t i=0;i<data.size()/stride;++i) planes[j*(data.size()/stride)+i]=data[i*stride+j];
    }
    const auto& input=stride>1?planes:data;
    Bytes out(ZSTD_compressBound(input.size()));
    std::unique_ptr<ZSTD_CCtx,decltype(&ZSTD_freeCCtx)> ctx(ZSTD_createCCtx(),ZSTD_freeCCtx);
    if(!ctx) throw std::bad_alloc();
    auto n=ZSTD_compress_usingDict(ctx.get(),out.data(),out.size(),input.data(),input.size(),
                                   ref?ref->data():nullptr,ref?ref->size():0,1);
    if(ZSTD_isError(n)) throw std::runtime_error(ZSTD_getErrorName(n));
    out.resize(n);
    return out;
}
inline bool unpack_cache(Bytes& out,const void* src,std::size_t n,const Bytes* ref=nullptr,std::size_t stride=1){
    if(!stride || out.size()%stride) return false;
    std::unique_ptr<ZSTD_DCtx,decltype(&ZSTD_freeDCtx)> ctx(ZSTD_createDCtx(),ZSTD_freeDCtx);
    if(!ctx || ZSTD_decompress_usingDict(ctx.get(),out.data(),out.size(),src,n,
        ref?ref->data():nullptr,ref?ref->size():0)!=out.size()) return false;
    if(stride>1){
        auto planes=out;
        for(std::size_t j=0;j<stride;++j)
            for(std::size_t i=0;i<out.size()/stride;++i) out[i*stride+j]=planes[j*(out.size()/stride)+i];
    }
    return true;
}
}
