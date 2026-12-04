#pragma once
#include "FrameCache.h"
#include "core/MathUtil.h"
#include "core/DemonRiftbolt.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace dt::win::riftboltArt {
// Follow the dominant connected opaque outline of the actual animation cell.
// The mask is sampled once per cell at bounded resolution, never per screen pixel.
inline std::vector<Vec2> trace(const FrameCache::Source& src) {
    using namespace Gdiplus;
    const int step = std::max(1, (std::max(src.w, src.h) + 127) / 128);
    const int w = (src.w + step - 1) / step, h = (src.h + step - 1) / step;
    if (!src.bmp || w <= 0 || h <= 0) return {};
    const Rect rect(src.x, src.y, src.w, src.h);
    BitmapData pixels{};
    if (src.bmp->LockBits(&rect, ImageLockModeRead, PixelFormat32bppARGB, &pixels) != Ok) return {};
    std::vector<unsigned char> mask(static_cast<size_t>(w) * h);
    for (int yy = 0; yy < src.h; ++yy) {
        const auto* row = static_cast<const BYTE*>(pixels.Scan0) + static_cast<ptrdiff_t>(yy) * pixels.Stride;
        for (int xx = 0; xx < src.w; ++xx)
            if (row[xx * 4 + 3] >= 144) mask[(yy / step) * w + xx / step] = 1;
    }
    src.bmp->UnlockBits(&pixels);
    const auto inside = [&](int x, int y) {
        return x >= 0 && x < w && y >= 0 && y < h && mask[y*w+x] != 0;
    };
    const int stride = w + 1;
    std::vector<unsigned char> edges((w+1)*(h+1));
    const int side[4] = {1, stride, -1, -stride};
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        if (!inside(x,y)) continue;
        const int k=y*stride+x;
        if (!inside(x,y-1)) edges[k] |= 1;
        if (!inside(x+1,y)) edges[k+1] |= 2;
        if (!inside(x,y+1)) edges[k+1+stride] |= 4;
        if (!inside(x-1,y)) edges[k+stride] |= 8;
    }
    std::vector<int> longest, loop;
    for (int k=0;k<static_cast<int>(edges.size());++k) while (edges[k]) {
        loop.clear();
        int pos=k, dir=0;
        do {
            int next=-1;
            for (int d : {(dir+1)%4,dir,(dir+3)%4,(dir+2)%4})
                if (edges[pos] & (1u<<d)) {next=d; break;}
            if (next<0) break;
            edges[pos]&=static_cast<unsigned char>(~(1u<<next));
            loop.push_back(pos);
            pos+=side[next]; dir=next;
        } while(pos!=k);
        if (pos==k && loop.size()>longest.size()) longest=loop;
    }
    if (longest.size()<12) return {};
    const auto top = std::min_element(longest.begin(),longest.end(),[&](int a,int b){
        return a/stride*stride*2+std::abs(a%stride-w/2)<b/stride*stride*2+std::abs(b%stride-w/2);
    });
    std::rotate(longest.begin(), top, longest.end());
    const int count=std::min(128,static_cast<int>(longest.size()));
    std::vector<Vec2> result;
    result.reserve(count);
    for(int i=0;i<count;++i){
        const int k=longest[i*longest.size()/count];
        result.push_back({std::clamp(static_cast<float>((k%stride)*step)/src.w,0.f,1.f),
                          std::clamp(static_cast<float>((k/stride)*step)/src.h,0.f,1.f)});
    }
    return result;
}
inline void draw(Gdiplus::Graphics& g, const std::vector<Vec2>& ring, float cx,float cy,
                 float width,float height,bool flip,float remaining,int seed) {
    using namespace Gdiplus;
    if(ring.empty()) return;  // No false rectangular outline for sprite-less enemies.
    const float u=std::clamp(1.f-remaining/demonRiftbolt::outlineLife,0.f,1.f);
    const float a=1.f-u*u;
    const float stroke=std::clamp(height*.018f,1.2f,4.5f);
    const int n=static_cast<int>(ring.size());
    Pen halo(Color(static_cast<BYTE>(102*a),223,37,22),stroke*4.f);
    Pen shadow(Color(static_cast<BYTE>(218*a),22,10,17),stroke*2.7f);
    Pen edge(Color(static_cast<BYTE>(238*a),255,97,56),stroke*1.6f);
    Pen tip(Color(static_cast<BYTE>(207*a),255,193,145),stroke*.66f);
    for(auto* p:{&halo,&shadow,&edge,&tip}) p->SetLineJoin(LineJoinBevel);
    for(int dir:{-1,1}) for(int part=0;part<2;++part) {
        const float finish=.07f+u*.55f-part*.084f;
        const float span=.065f+.055f*std::sin(u*3.14159f);
        if(finish<=0.f) continue;
        PointF path[9];
        for(int k=0;k<9;++k) {
            const float p=std::max(0.f,finish-span*(1.f-k/8.f));
            const int i=(n+(dir*static_cast<int>(p*n))%n)%n;
            const Vec2 v=ring[i];
            const Vec2 before=ring[(i+n-2)%n], after=ring[(i+2)%n];
            Vec2 norm{(after.y-before.y)*height,-(after.x-before.x)*width};
            norm=norm.normalized();
            const float jag=stroke*(.90f+.55f*std::sin(i*1.47f+seed*.31f));
            const float x=(v.x-.5f)*width+norm.x*jag;
            path[k]={cx+(flip?-x:x),cy+(v.y-.5f)*height+norm.y*jag};
        }
        for(auto* p:{&halo,&shadow,&edge}) g.DrawLines(p,path,9);
        if(part==0) g.DrawLines(&tip,path+5,4);
    }
}
}  // namespace dt::win::riftboltArt
