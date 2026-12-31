// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "kernel_layout.hpp"
#include <cstdint>
#ifndef SLANG_PRELUDE_NAMESPACE
#define SLANG_PRELUDE_NAMESPACE rm_host
#endif
#include <slang-cpp-prelude.h>
#include <vector>
namespace reamier { struct Scene; }
namespace reamier::detail {
using Pixel=rm_host::float4;
using Pixels=std::vector<Pixel>;
struct DirtyRows {unsigned begin,end;};
void cpu_dispatch(const Constants&,Pixels& out,const Pixels& a,
                  const Pixels* b=nullptr,const Pixels* mask=nullptr,
                  const std::vector<std::uint8_t>* src=nullptr,
                  std::vector<std::uint8_t>* dst=nullptr,
                  const std::vector<float>* baked=nullptr,
                  const std::vector<DirtyRows>* dirty=nullptr,const Scene* scene=nullptr);
}
