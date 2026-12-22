// SPDX-License-Identifier: GPL-3.0-or-later
#include "yuv_preview_policy.hpp"
#include <array>
#include <iostream>
#include <limits>

int main() {
    using namespace reamier::detail;
    int major,width,height,layout;
    bool wanted,standard,center;
    unsigned expected;
    std::size_t count=0;
    while(std::cin>>major>>width>>height>>layout>>wanted>>standard>>center>>expected){
        if(static_cast<unsigned>(yuv_preview_mode(wanted,standard,center,major,layout,width,height))!=expected) return 1;
        ++count;
    }
    const auto yuv420=packed_yuv420(1280,720,false),nv12=packed_yuv420(3840,2160,true);
    if(yuv420.rows[1]!=360 || yuv420.row_bytes[1]!=640 || yuv420.total!=1382400 ||
       nv12.rows[1]!=1080 || nv12.rows[2]!=0 || nv12.row_bytes[1]!=3840 || nv12.total!=12441600)
        return 2;
    // No padding bytes may escape; both signs must point inside the same live AVBuffer.
    if(!plane_inside(0,16,8,3,48) || !plane_inside(32,-16,8,3,48) ||
       plane_inside(0,-16,8,3,48) || plane_inside(33,16,8,3,48) ||
       plane_inside(0,7,8,3,48) || plane_inside(0,0,8,3,48) ||
       plane_inside(0,std::numeric_limits<int>::min(),8,3,48) ||
       plane_inside(0,16,0,3,48) || plane_inside(0,16,8,0,48)) return 3;
    std::array<std::uint8_t,24> source{1,2,3,4,255,255,255,255, 5,6,7,8,254,254,254,254,
        9,10,11,12,253,253,253,253};
    std::array<std::uint8_t,12> output{};
    copy_yuv_rows(output.data(),source.data()+16,-8,4,3);
    const std::array<std::uint8_t,12> expect{9,10,11,12,5,6,7,8,1,2,3,4};
    if(output!=expect) return 4;
    if(count!=18432) return 5;
    std::cout<<count<<" YUV admission decisions match Lean; payload/strides passed\n";
}
