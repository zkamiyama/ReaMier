// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "viewer_math.hpp"
#include "reamier/model.hpp"

namespace rv::gizmo {
struct Values {
    double x=0,y=0,sx=1,sy=1,degrees=0;
};

// The selected Transform works in composition pixels about the image centre.
// canvas maps its output through subsequent transforms and the parent chain.
struct Frame {
    Values values;
    reamier::Affine canvas=reamier::identity_affine;

    Guide project(const View& view) const {
        Guide g;
        if(!valid(view))return g;
        g.shape=Guide::Shape::transform;
        g.points.reserve(6);
        const auto center=pivot(view);
        g.points.push_back(center);
        const auto a=values.degrees*radians,c=std::cos(a),s=std::sin(a);
        const auto halfX=.5*view.iw*values.sx,halfY=.5*view.ih*values.sy;
        // The renderer samples with the inverse affine. Draw its forward
        // transform: scale, rotate clockwise, then translate.
        auto screen=[&](double x,double y) {
            return point(view,values.x+c*x-s*y,values.y+s*x+c*y);
        };
        auto inset=[](int x,int extent) {
            return extent>=14 && x>=-1 && x<=extent ? std::clamp(x,6,extent-7) : x;
        };
        for(int i=1;i<=4;++i) {
            const auto [x,y]=screen((i==1 || i==4)?-halfX:halfX,i<=2?-halfY:halfY);
            g.points.emplace_back(inset(x,view.w),inset(y,view.h));
        }
        // Place the knob beyond the top edge where possible. At Fit, or
        // when zoomed in, move it back along the same rotation axis.
        const auto [tx,ty]=screen(0,-halfY);
        const double dx=double(tx)-center.first,dy=double(ty)-center.second;
        const auto length=std::hypot(dx,dy);
        const auto ux=length?dx/length:0.,uy=length?dy/length:-1.;
        auto room=[](int p,double u,int extent) {
            if(u==0)return 1e10;
            return (double(u>0?extent-7:6)-p)/u;
        };
        const auto space=std::min(room(center.first,ux,view.w),room(center.second,uy,view.h));
        const auto distance=length+24<=space ? length+24 :
            std::max(0.,std::min(space,std::max(16.,length-24)));
        g.points.emplace_back(center.first+int(std::round(ux*distance)),
                              center.second+int(std::round(uy*distance)));
        return g;
    }

    std::optional<Values> edit(const View& view,std::size_t slot,
            std::pair<int,int> press,std::pair<int,int> current) const noexcept {
        if(slot>=6 || !valid(view) || !inside(0,view.w,current.first) ||
           !inside(0,view.h,current.second))return {};
        // Use the original press, not the rounded/inset handle location.
        // This also keeps preview and commit independent of event cadence.
        const auto scale=determinant()*view.scale();
        auto local=[&](auto p,auto origin) {
            const double x=double(p.first)-origin.first,y=double(p.second)-origin.second;
            return std::make_pair((canvas[4]*x-canvas[1]*y)/scale,
                                  (canvas[0]*y-canvas[3]*x)/scale);
        };
        const auto [dx,dy]=local(current,press);
        auto next=values;
        if(slot==0) {
            next.x=std::clamp(values.x+dx,-16384.,16384.);
            next.y=std::clamp(values.y+dy,-16384.,16384.);
        } else if(slot<=4) {
            const auto a=values.degrees*radians,c=std::cos(a),s=std::sin(a);
            next.sx=std::clamp(values.sx+(slot==1 || slot==4?-2:2)*(c*dx+s*dy)/view.iw,.01,16.);
            next.sy=std::clamp(values.sy+(slot<=2?-2:2)*(c*dy-s*dx)/view.ih,.01,16.);
        } else {
            const auto center=pivot(view);
            if(press==center || current==center)return {};
            const auto [x,y]=local(press,center);
            const auto [u,v]=local(current,center);
            const auto angle=std::atan2(x*v-y*u,x*u+y*v);
            next.degrees=std::clamp(values.degrees+angle/radians,-3600.,3600.);
        }
        return next;
    }

private:
    static constexpr double radians=3.14159265358979323846/180;
    double determinant() const {return canvas[0]*canvas[4]-canvas[1]*canvas[3];}
    bool valid(const View& view) const {
        return view.w>0 && view.h>0 && view.iw>0 && view.ih>0 &&
            view.scale()>0 && std::isfinite(view.scale()) &&
            std::isfinite(view.panX) && std::isfinite(view.panY) &&
            std::isfinite(determinant()) && std::abs(determinant())>=1e-14 &&
            std::isfinite(canvas[2]) && std::isfinite(canvas[5]) &&
            std::abs(values.x)<=16384 && std::abs(values.y)<=16384 &&
            values.sx>=.01 && values.sx<=16 && values.sy>=.01 && values.sy<=16 &&
            std::abs(values.degrees)<=3600;
    }
    std::pair<int,int> point(const View& view,double x,double y) const {
        return view.screen(.5+(canvas[0]*x+canvas[1]*y+canvas[2])/view.iw,
                           .5+(canvas[3]*x+canvas[4]*y+canvas[5])/view.ih);
    }
    std::pair<int,int> pivot(const View& view) const { return point(view,values.x,values.y); }
};
}
