// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <vector>
namespace reamier::detail {
struct VectorCommand {
    char op;
    double x=0,y=0,cx=0,cy=0,dx=0,dy=0;
};
using VectorPath=std::vector<VectorCommand>;
constexpr bool vector_ready(bool graphics,bool complete,bool outlines,bool cancelled) {
    return graphics && complete && outlines && !cancelled;
}
constexpr bool vector_row(int first,int height,int y) {
    return y>=first && y-first<height;
}
}
