// SPDX-License-Identifier: GPL-3.0-or-later
// Subtract the integer pivot BEFORE conversion to float. This preserves
// the half-cell center of even counts even when the pivot exceeds 2^24.
float cloneDelta(int i,int n) {
    return float(i-(n-1)/2)-.5f*float((n-1)&1);
}

int cloneFirst(float pos,float spacing,int n,int span) {
    if(n<=span || spacing==0.f) return 0;
    int pivot=(n-1)/2;
    float shift=pos/spacing+.5f*float((n-1)&1);
    if(shift<= -float(pivot)) return 0;
    if(shift>=float(n-1-pivot)) return n-span;
    return clamp(pivot+int(floor(shift))-span/2,0,n-span);
}

// Reduce the angle before multiplying by the high index bits. A large
// off-screen run must not throw away a small per-copy rotation.
float cloneDegrees(float degree,int i) {
    float result=0.f;
    [unroll] for(int j=0;j<4;++j) {
        result+=fmod(degree*float(i&255),360.f);
        i=i>>8;
        degree=fmod(degree*256.f,360.f);
    }
    return result;
}

float4 effect_cloner(int2 xy,float4 src) {
    float4 a=control4(0),b=control4(4);
    int mode=int(a.x),count=int(a.y)+65536*int(control(11));
    int columns=min(int(b.x)+65536*int(control(12)),count),rows=1+(count-1)/columns;
    float2 size=dimensions(),center=.5f*(size-1.f),spacing=a.zw*size;
    float invScale=1.f/control(8),opacity=control(9);
    if(opacity==0.f) return 0.f;
    float2 pos=turn(float2(xy)-center,-b.z*tauFX/360.f);
    int nx=p.source_size.x,ny=p.source_size.y;
    int x0=0,y0=0;
    if(mode==2) {
        x0=cloneFirst(pos.x,spacing.x,columns,nx);
        y0=cloneFirst(pos.y,spacing.y,rows,ny);
    } else if(mode==0) {
        x0=p.color.z>0.f ? cloneFirst(pos.y,spacing.y,count,nx) :
                            cloneFirst(pos.x,spacing.x,count,nx);
    }
    int local=(xy.y-p.bounds.x)*int(size.x)+xy.x;
    float4 result=0.f;
    if(p.parameter_span.z>0) result=readB(local);

    // Only visit the inverse-mapped neighborhood, in row-major order.
    // The previous batch, if any, stays in full working precision.
    [loop] for(int j=p.parameter_span.z;j<p.parameter_span.w;++j) {
        int i=j;
        float2 delta;
        if(mode==1) {
            float step=control(10)*(float(i)/float(count));
            delta=turn(pos,-step*tauFX/360.f)+float2(0.f,b.y*size.y);
        } else if(mode==2) {
            int2 cell=int2(x0+j%nx,y0+j/nx);
            int base=cell.y*columns;
            if(cell.x>=count-base) break;
            i=base+cell.x;
            delta=pos-float2(cloneDelta(cell.x,columns),cloneDelta(cell.y,rows))*spacing;
        } else {
            i=x0+j;
            delta=pos-cloneDelta(i,count)*spacing;
        }
        if(b.w!=0.f) delta=turn(delta,-cloneDegrees(b.w,i)*tauFX/360.f);
        float2 q=delta*invScale+center;
        if(all(q> -1.f) && all(q<size))
            result=over(spatialBilinear(q,false)*opacity,result);
    }
    // Identical, coincident copies compose exactly by binary doubling.
    if(p.color.w!=0.f) {
        float4 layer=result;
        result=0.f;
        [loop] for(int n=count;n>0;n=n>>1) {
            if((n&1)!=0) result=over(layer,result);
            layer=over(layer,layer);
        }
    }
    return result;
}
