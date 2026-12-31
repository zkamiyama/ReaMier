// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "kernel_plan.hpp"
#include "glyph_outlines.hpp"
#include <array>
#include <cmath>
#include <utility>

namespace reamier::detail::art {
constexpr double pi=3.14159265358979323846;
struct Point { double x,y; };
struct Matrix {
    double a=1,b=0,c=0,d=1,x=0,y=0;
    Point at(double u,double v) const {return {a*u+b*v+x,c*u+d*v+y};}
    Matrix operator*(const Matrix& m) const {
        auto p=at(m.x,m.y);
        return {a*m.a+b*m.c,a*m.b+b*m.d,c*m.a+d*m.c,c*m.b+d*m.d,p.x,p.y};
    }
};
inline Matrix translate(double x,double y) {return {1,0,0,1,x,y};}
inline Matrix scale(double x,double y) {return {x,0,0,y};}
inline Matrix rotate(double degrees) {
    double c=std::cos(degrees*pi/180),s=std::sin(degrees*pi/180);
    return {c,-s,s,c};
}
struct RGBA {float x,y,z,w;};
struct Draw {
    std::shared_ptr<const VectorPath> path;
    Matrix matrix;
    RGBA color{};
    double stroke=0;
    bool winding=false;
};
struct Plan {std::vector<Draw> draws; std::size_t used=0;};

// Eight arcs keep even a full-frame ellipse within a fraction of a pixel.
inline void oval(VectorPath& p,double x,double y,double rx,double ry) {
    constexpr double k=.265216489839544;
    p.push_back({'M',x+rx,y});
    double a=1,b=0;
    for(int i=1;i<=8;++i) {
        double c=std::cos(i*pi/4),s=std::sin(i*pi/4);
        p.push_back({'C',x+c*rx,y+s*ry,x+(a-b*k)*rx,y+(b+a*k)*ry,
                         x+(c+s*k)*rx,y+(s-c*k)*ry});
        a=c;b=s;
    }
    p.push_back({'Z'});
}
inline void polygon(VectorPath& p,const Effect& fx,int sides) {
    std::vector<std::array<double,6>> nodes;
    while(fx.parameters.count("vertex_"+std::to_string(6*nodes.size()))) {
        std::array<double,6> v{};
        for(int i=0;i<6;++i)v[i]=fx.parameters.at("vertex_"+std::to_string(6*nodes.size()+i));
        nodes.push_back(v);
    }
    if(nodes.empty()) {
        for(int i=0;i<sides;++i) {
            const double theta=pi*(2*i+1)/sides;
            p.push_back({i?'L':'M',std::cos(theta),std::sin(theta)});
        }
    } else {
        p.push_back({'M',nodes.front()[0],nodes.front()[1]});
        for(std::size_t i=0;i<nodes.size();++i) {
            auto& a=nodes[i];auto& b=nodes[(i+1)%nodes.size()];
            if(a[4] || a[5] || b[2] || b[3])
                p.push_back({'C',b[0],b[1],a[0]+a[4],a[1]+a[5],b[0]+b[2],b[1]+b[3]});
            else p.push_back({'L',b[0],b[1]});
        }
    }
    p.push_back({'Z'});
}

template<class Check>
Plan prepare(const std::vector<Effect>& stages,int w,int h,Check check) {
    Plan plan;
    const auto center=translate(w*.5,h*.5),origin=translate(-w*.5,-h*.5);
    for(auto& fx:stages) {
        check();
        if(!fx.enabled) {++plan.used;continue;}
        if(fx.service=="reamier.transform") {
            Constants k{};
            if(set_transform(k,fx)) {
                auto m=center*translate(k.values[4],k.values[5])*
                    rotate(parameter(fx,"rotation_degrees",0,-3600,3600))*
                    scale(parameter(fx,"scale_x",1,.01,16),parameter(fx,"scale_y",1,.01,16))*origin;
                for(auto& draw:plan.draws)draw.matrix=m*draw.matrix;
            }
        } else if(fx.service=="reamier.opacity") {
            check_parameters(fx,{"value"});
            auto alpha=float(parameter(fx,"value",1,0,1));
            if(alpha!=1 && !plan.draws.empty()) {
                if(plan.draws.size()==1)plan.draws.front().color.w*=alpha;
                else plan.draws.push_back({{},Matrix{},{0,0,0,alpha}});
            }
        } else {
            const auto* spec=point_effect(fx.service);
            if(!spec)break;
            const auto id=spec->id;
            if(id!=PointId::cloner && id!=PointId::shape_fill && id!=PointId::shape_stroke &&
               id!=PointId::ellipse && id!=PointId::readout)break;
            // Retain the shader path's schema validation, including saved payloads.
            auto k=standalone_point(fx,*spec);
            auto& v=k.values;
            if(id==PointId::cloner) {
                const int n=clone_index(v[1],v[11]);
                // Large runs and groups are handled by the bounded shader batches
                // after rasterizing their input. Never truncate an authored count.
                if(plan.draws.size()!=1 || n>512)break;
                auto src=plan.draws.front();
                int mode=int(v[0]),cols=std::min(n,clone_index(v[4],v[12])),rows=1+(n-1)/cols;
                plan.draws.clear();
                for(int i=0;i<n;++i) {
                    if(!(i%32))check();
                    double x=(i-(n-1)*.5)*v[2]*w,y=(i-(n-1)*.5)*v[3]*h,deg=v[6];
                    if(mode==1) {x=0;y=-v[5]*h;deg+=double(v[10])*i/n;}
                    if(mode==2) {x=(i%cols-(cols-1)*.5)*v[2]*w;y=(i/cols-(rows-1)*.5)*v[3]*h;}
                    auto copy=src;
                    copy.matrix=center*rotate(deg)*translate(x,y)*rotate(double(v[7])*i)*
                                scale(v[8],v[8])*origin*src.matrix;
                    copy.color.w*=v[9];
                    plan.draws.push_back(copy);
                }
            } else {
                Draw d;
                d.color={v[5],v[6],v[7],1};
                if(id==PointId::readout) {
                    if(!fx.caption || !(d.path=glyph_outlines(*fx.caption)))break;
                    double z=double(v[4])/fx.caption->height;
                    d.matrix=translate(v[2]*w,v[3]*h)*scale(z,z);
                    d.winding=true;
                } else {
                    auto path=std::make_shared<VectorPath>();
                    if(id==PointId::ellipse) {
                        double rx=v[2]*w,ry=v[3]*h;
                        double t=v[5]==0?v[4]*.5/std::min(rx,ry):0;
                        oval(*path,v[0]*w,v[1]*h,rx*(1+t),ry*(1+t));
                        if(t>0 && t<1)oval(*path,v[0]*w,v[1]*h,rx*(1-t),ry*(1-t));
                        d.color={v[6],v[7],v[8],1};
                    } else {
                        polygon(*path,fx,int(v[4]));
                        for(auto& cmd:*path) {
                            auto pos=[&](double& x,double& y) {
                                x=w*(v[0]+.5*v[2]*x);y=h*(v[1]+.5*v[3]*y);
                            };
                            pos(cmd.x,cmd.y);pos(cmd.cx,cmd.cy);pos(cmd.dx,cmd.dy);
                        }
                        if(id==PointId::shape_stroke)d.stroke=v[8];
                    }
                    d.path=path;
                }
                plan.draws.push_back(d);
            }
        }
        ++plan.used;
    }
    if(plan.draws.empty())plan.used=0;
    return plan;
}

struct Edge {double x,y,end,slope;int direction;};
struct Outline {
    std::vector<Edge> edges;
    double left=1e30,right=-1e30,top=1e30,bottom=-1e30;
    void line(Point a,Point b) {
        if(a.y==b.y)return;
        const int dir=a.y<b.y?1:-1;
        if(dir<0)std::swap(a,b);
        left=std::min({left,a.x,b.x});right=std::max({right,a.x,b.x});
        top=std::min(top,a.y);bottom=std::max(bottom,b.y);
        edges.push_back({a.x,a.y,b.y,(b.x-a.x)/(b.y-a.y),dir});
    }
};
inline Point mid(Point a,Point b) {return {(.5*a.x+.5*b.x),(.5*a.y+.5*b.y)};}
inline double error(double a,double b,double c) {return std::abs(a-2*b+c);}
template<class Emit>
void flatten(Point a,Point b,Point c,Point d,const Matrix& m,int level,Emit& emit) {
    auto u=m.at(a.x,a.y),v=m.at(b.x,b.y),s=m.at(c.x,c.y),t=m.at(d.x,d.y);
    if(level==12 || std::max({error(u.x,v.x,s.x),error(u.y,v.y,s.y),
                               error(v.x,s.x,t.x),error(v.y,s.y,t.y)})<.13) {
        emit(a,d);return;
    }
    auto ab=mid(a,b),bc=mid(b,c),cd=mid(c,d),p=mid(ab,bc),q=mid(bc,cd),r=mid(p,q);
    flatten(a,ab,p,r,m,level+1,emit);
    flatten(r,q,cd,d,m,level+1,emit);
}
template<class Emit>
void walk(const VectorPath& path,const Matrix& m,Emit emit) {
    Point a{},first{};
    for(auto& command:path) {
        Point b{command.x,command.y};
        if(command.op=='M')first=b;
        else if(command.op=='C')
            flatten(a,{command.cx,command.cy},{command.dx,command.dy},b,m,0,emit);
        else {
            if(command.op=='Z')b=first;
            emit(a,b);
        }
        a=b;
    }
}

template<class Check>
Outline outline(const Draw& d,Check check) {
    Outline out;
    auto m=d.matrix;
    auto line=[&](Point a,Point b) {
        if(!(out.edges.size()%1024))check();
        if(out.edges.size()>=262144)
            throw RenderError(RenderErrorCode::unsupported_effect,"Vector path exceeds subdivision budget");
        out.line(m.at(a.x,a.y),m.at(b.x,b.y));
    };
    if(!d.stroke)walk(*d.path,m,line);
    else {
        // Round joins and stroke widths live in layer coordinates. Form
        // the union with non-zero winding, then transform the full outline.
        VectorPath disk;
        walk(*d.path,m,[&](Point a,Point b){
            double dx=b.x-a.x,dy=b.y-a.y,length=std::hypot(dx,dy);
            if(!length)return;
            double r=d.stroke*.5,nx=-dy*r/length,ny=dx*r/length;
            Point p{a.x-nx,a.y-ny},q{b.x-nx,b.y-ny},u{b.x+nx,b.y+ny},v{a.x+nx,a.y+ny};
            line(p,q);line(q,u);line(u,v);line(v,p);
            disk.clear();oval(disk,a.x,a.y,r,r);walk(disk,m,line);
        });
    }
    return out;
}
inline int bounded(double n,int w) {return int(std::clamp(n,0.,double(w)));}

// There is no intermediate bitmap. Integrate horizontal spans analytically,
// sampling eight scanlines per output row, including at Vulkan tile edges.
template<class Pixel,class Check>
void paint(const Plan& plan,int w,int first,int rows,Pixel* pixels,Check check) {
    check();
    std::fill_n(pixels,std::size_t(w)*rows,Pixel{0,0,0,0});
    std::vector<float> coverage(w);
    std::vector<std::pair<double,int>> hits;
    int minX=w,maxX=0,minY=first+rows,maxY=first;
    for(auto& draw:plan.draws) {
        check();
        auto color=draw.color;
        if(!draw.path) {
            for(int y=minY;y<maxY;++y) {
                if(!(y%16))check();
                for(int x=minX;x<maxX;++x) {
                    auto& p=pixels[(y-first)*w+x];
                    p.x*=color.w;p.y*=color.w;p.z*=color.w;p.w*=color.w;
                }
            }
            continue;
        }
        if(!color.w)continue;
        auto shape=outline(draw,check);
        const int x0=bounded(shape.left,w),x1=bounded(std::ceil(shape.right),w);
        int begin=std::max(first,bounded(shape.top,first+rows));
        int end=bounded(std::ceil(shape.bottom),first+rows);
        if(x1<=x0 || begin>=end)continue;
        minX=std::min(minX,x0);maxX=std::max(maxX,x1);
        minY=std::min(minY,begin);maxY=std::max(maxY,end);
        std::sort(shape.edges.begin(),shape.edges.end(),[](auto& a,auto& b){return a.y<b.y;});
        std::vector<const Edge*> active;
        std::size_t next=0;
        for(int y=begin;y<end && vector_row(first,rows,y);++y) {
            if(!(y%16))check();
            std::fill(coverage.begin()+x0,coverage.begin()+x1,0.f);
            for(int i=0;i<8;++i) {
                double line=y+(i+.5)/8.;
                while(next<shape.edges.size() && shape.edges[next].y<=line)
                    active.push_back(&shape.edges[next++]);
                hits.clear();
                std::size_t n=0;
                for(auto e:active)if(e->end>line) {
                    active[n++]=e;
                    hits.emplace_back(e->x+(line-e->y)*e->slope,e->direction);
                }
                active.resize(n);
                std::sort(hits.begin(),hits.end());
                int winding=0;
                double start=0;
                for(auto hit:hits) {
                    double x=std::clamp(hit.first,0.,double(w));
                    if(winding && x>start) {
                        for(int j=int(start);j<x;++j)
                            coverage[j]+=float((std::min(j+1.,x)-std::max(double(j),start))*.125);
                    }
                    start=x;
                    if(draw.winding || draw.stroke)winding+=hit.second;
                    else winding^=1;
                }
            }
            for(int x=x0;x<x1;++x)if(coverage[x]>0) {
                auto& p=pixels[(y-first)*w+x];
                float a=std::min(coverage[x],1.f)*color.w,b=1-a;
                p.x=a*color.x+b*p.x;p.y=a*color.y+b*p.y;p.z=a*color.z+b*p.z;p.w=a+b*p.w;
            }
        }
    }
}
} // namespace reamier::detail::art
