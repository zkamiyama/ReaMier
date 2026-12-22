// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_viewport.hpp"
#include <iostream>
#include <stdexcept>
#include <string_view>
using namespace rv;
using namespace rv::viewport;
void require(bool result,const char* what){if(!result)throw std::runtime_error(what);}
int main(int argc,char** argv){
    if(argc==2 && std::string_view(argv[1])=="--oracle"){
        std::string op;unsigned rows=0;
        while(std::cin>>op){
            if(op=="route"){
                int flags,expected;std::cin>>flags>>expected;
                require(post_display_route(flags&1,flags&2,flags&4,flags&8)==bool(expected),"Lean route mismatch");
            }else{
                int factor,at,want;std::cin>>factor>>at>>want;
                require(op=="sample" || op=="part","unknown viewport oracle row");
                const int src=op=="sample"?24:1;
                require(sample({0,src,0,src*factor},at)==want,"Lean texel mismatch");
            }
            ++rows;
        }
        require(rows==194,"incomplete viewport oracle");
        std::cout<<rows<<" Lean viewport decisions/texels, zero differences\n";
    }
    unsigned checked=0,mattes=0,clipped=0;
    for(int w:{5,8,16,21}) for(int h:{5,7,8,17}) for(int iw:{2,5,11}) for(int ih:{2,6,9})
    for(int factor:{1,2,4}) for(double dx:{-21.,-3.,-1.,-.5,0.,.2,.5,1.,3.,21.})
    for(double dy:{-11.,-2.5,0.,1.5,2.,19.}){
        View v{w,h,iw,ih,factor/std::min(double(w)/iw,double(h)/ih),dx,dy,0};
        if(auto p=make(v)){
            ++checked;if(!p->count)++mattes;
            require(p->count<=9 && p->fits(iw,ih,w,h),"unbounded or mismatched viewport plan");
            for(unsigned i=0;i<p->count;++i){
                const auto& rr=p->regions[i];
                if(rr.x.dst0==0 || rr.y.dst0==0 || rr.x.dst1==w || rr.y.dst1==h)++clipped;
                for(auto seg:{rr.x,rr.y}){
                    const int ns=seg.src1-seg.src0,nd=seg.dst1-seg.dst0;
                    require(nd>0 && ns>0 && (ns==1 ? nd<=factor : nd==factor*ns),"unexpected scaled fragment");
                    for(int j=seg.dst0;j<seg.dst1;++j)
                        require(((2*(j-seg.dst0)+1)*ns)%(2*nd)!=0,"source boundary tie");
                }
            }
            for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                const auto expected=v.source(x,y);
                unsigned hits=0;
                for(unsigned i=0;i<p->count;++i){
                    const auto& r=p->regions[i];
                    if(inside(r.x.dst0,r.x.dst1,x) && inside(r.y.dst0,r.y.dst1,y)){
                        ++hits;
                        require(std::make_pair(sample(r.x,x),sample(r.y,y))==expected,"viewport source identity differs");
                    }
                }
                require(hits==unsigned(inside(0,iw,expected.first)&&inside(0,ih,expected.second)),"viewport holes or overlapping blits");
            }
        }
    }
    require(checked>14000 && mattes>1000 && clipped>1000,"viewport corpus not representative");
    require(!make({20,20,20,20,1.25,0,0,0}),"fractional camera wrongly accepted");
    require(!make({100,100,64,64,1.,0,0,0}),"non-integer physical scale wrongly accepted");
    require(!make({32,32,16,16,1.,NAN,0,0}),"invalid camera wrongly accepted");
    require(!make({20000,20,20,20,1.,0,0,0}),"oversized viewport wrongly accepted");
    Plan malformed{1,1,2,2};
    malformed.count=2;malformed.regions[0]=malformed.regions[1]={{0,1,0,2},{0,1,0,2}};
    require(!malformed.fits(1,1,2,2),"overlapping plan should not enter Vulkan");
    malformed.count=1;malformed.regions[0].x.src1=2;
    require(!malformed.fits(1,1,2,2),"outside source plan should not enter Vulkan");
    for(int flags=0;flags<16;++flags)
        require(post_display_route(flags&1,flags&2,flags&4,flags&8)==(flags==7),"wrong feature gate");
    std::cout<<checked<<" viewport plans, "<<mattes<<" matte, "<<clipped<<" clipped regions; exact texel oracle passed\n";
}
