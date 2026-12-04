#pragma once

#include "core/DemonTwinShear.h"
#include "core/World.h"
#include "Sprites.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace dt::win::twinShearArt {
inline constexpr int fps = 25;
struct Atlas { const char* key; int w, h, frames, columns; };
inline constexpr std::array<Atlas,3> atlases{{
    {"left",108,226,30,6}, {"right",108,226,30,6}, {"pop",83,69,1,1}
}};
struct SurfaceView {
    uint32_t* pixels = nullptr;
    int width = 0, height = 0;
};

inline float smooth(float a, float b, float t) { return demonTwinShear::ease((t-a)/(b-a)); }
inline Gdiplus::Color color(float a, int r, int g, int b) {
    return Gdiplus::Color(static_cast<BYTE>(std::clamp(a,0.f,255.f)),
        static_cast<BYTE>(r),static_cast<BYTE>(g),static_cast<BYTE>(b));
}
inline float closing(float t) { return 1.f-smooth(1.067f,1.175f,t); }

inline void sprite(Gdiplus::Graphics& g, const PreparedFxTrack* track, int i,
                   float x, float y, float scale, float pivotX, float pivotY, float opacity) {
    using namespace Gdiplus;
    if (!track || track->empty() || opacity < .008f) return;
    const auto& f=(*track)[static_cast<size_t>(std::clamp(i,0,static_cast<int>(track->size())-1))];
    if (!f.bitmap) return;
    const Gdiplus::RectF to(x+(f.x-pivotX)*scale,y+(f.y-pivotY)*scale,f.w*scale,f.h*scale);
    if (!g.IsVisible(to)) return;
    ImageAttributes attr;
    ColorMatrix matrix={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,opacity,0},{0,0,0,0,1}}};
    attr.SetColorMatrix(&matrix);
    g.DrawImage(f.bitmap.get(),to,0.f,0.f,static_cast<float>(f.w),static_cast<float>(f.h),
                UnitPixel,opacity<.999f?&attr:nullptr);
}

// Desktop mode composites over Windows and intentionally never reads desktop/window pixels.
// Sparse tinted game-owned seam shapes show the same bend where transparent space has no texture.
inline void scenery(Gdiplus::Graphics& g, const TwinShearZone& z, bool preview) {
    using namespace Gdiplus;
    using namespace demonTwinShear;
    const float t=z.elapsed;
    const float strength=smooth(leadStart-.015f,.53f,t)*(1.f-smooth(1.08f,1.345f,t));
    if (strength<.004f) return;
    const float x=z.center.x, y=z.center.y, depth=z.span*depthRatio;
    const float d=z.span/baseSpan;
    if (preview) {
        Pen tiles(color(44.f*strength,143,132,141),1.1f*d);
        for (int row=-2;row<=3;++row) {
            const float gy=y+depth*(static_cast<float>(row)*.39f);
            g.DrawLine(&tiles,x-z.span*1.12f,gy,x+z.span*1.12f,gy);
            if (row<3) for (int col=-3;col<=3;++col) {
                const float gx=x+z.span*(col*.32f+(row%2)*.12f);
                g.DrawLine(&tiles,gx,gy,gx+(gx-x)*.05f,gy+depth*.39f);
            }
        }
        Pen pillars(color(37.f*strength,144,132,142),1.3f*d);
        for (int i : {-3,-2,-1,1,2,3}) {
            const float a=x+i*z.span*.31f;
            g.DrawLine(&pillars,a,y-depth*2.8f,a,y-depth*.62f);
        }
    } else {
        for (int side : {-1,1}) {
            const float tx=x+offset(t,z.span,side,z.facingLeft);
            for (int j=0;j<4;++j) {
                const float h=y-depth+depth*.51f*j;
                const float k=static_cast<float>(side)*d;
                const PointF points[]={{tx+k*4,h},{tx+k*14,h+2*d},
                    {tx+k*20,h+10*d},{tx+k*39,h+10*d},{tx+k*53,h+13*d}};
                Pen seam(color((71.f-j*6.f)*strength,121,108,118),1.25f*d);
                g.DrawLines(&seam,points,5);
            }
        }
    }
}

// Remap only a bounded patch of this application's premultiplied render surface.
// No screen/window capture, per-pixel reads outside the patch, or idle-frame cost.
inline void refract(Gdiplus::Graphics& g, SurfaceView dst,
                    const std::vector<TwinShearZone>& zones) {
    using namespace Gdiplus;
    using namespace demonTwinShear;
    if (!dst.pixels || dst.width<=0 || dst.height<=0 || zones.empty()) return;
    PointF transform[]={{0,0},{1,1}};
    if (g.TransformPoints(CoordinateSpaceDevice,CoordinateSpaceWorld,transform,2)!=Ok) return;
    const float sx=transform[1].X-transform[0].X, sy=transform[1].Y-transform[0].Y;
    if (sx<=0.f || sy<=0.f) return;
    const auto px=[&](float x) {return transform[0].X+x*sx;};
    const auto py=[&](float y) {return transform[0].Y+y*sy;};
    size_t budget=260000;
    bool flushed=false;
    // Scratch is reused across presentation frames on the render thread.
    static thread_local std::vector<uint32_t> scratch;
    struct Echo { float x, width, gain; int sign; };
    for (const auto& z:zones) {
        const float t=z.elapsed;
        if (t<leadStart || t>=duration || z.span<=1.f) continue;
        const float u=z.span/baseSpan;
        const int l=std::clamp(static_cast<int>(std::floor(px(z.center.x-z.span-18.f*u))),0,dst.width);
        const int r=std::clamp(static_cast<int>(std::ceil(px(z.center.x+z.span+18.f*u))),0,dst.width);
        const int y0=std::clamp(static_cast<int>(std::floor(py(z.center.y-104.f*u))),0,dst.height);
        const int y1=std::clamp(static_cast<int>(std::ceil(py(z.center.y+88.f*u))),0,dst.height);
        const int width=r-l, height=y1-y0;
        if (width<2 || height<2) continue;
        const size_t count=static_cast<size_t>(width)*height;
        if (count>budget) continue;
        std::array<Echo,8> echoes{};
        int n=0;
        constexpr float lag[]={0.f,.055f,.114f,.18f}, alpha[]={1.f,.67f,.42f,.24f};
        for (const int side : {-1,1}) for (int j=0;j<4;++j) {
            const float when=t-lag[j];
            if (when<start(side,z.facingLeft) || when>=meetTime+.056f) continue;
            const float v=std::fabs(offset(when+.018f,z.span,side,z.facingLeft)-
                                    offset(when-.018f,z.span,side,z.facingLeft))/(.036f*z.span);
            const float speed=.64f+.36f*smooth(.75f,3.6f,v);
            const float touch=smooth(start(side,z.facingLeft),start(side,z.facingLeft)+.10f,when);
            const float relax=1.f-smooth(1.142f,1.35f,t);
            echoes[n++]={px(z.center.x+offset(when,z.span,side,z.facingLeft)),
                (49.f+20.f*speed)*u*sx,alpha[j]*speed*touch*relax,-side};
        }
        if (!n) continue;
        budget-=count;
        if (!flushed) {g.Flush(FlushIntentionSync); flushed=true;}
        scratch.resize(count);
        for(int row=0;row<height;++row)
            std::memcpy(scratch.data()+static_cast<size_t>(row)*width,
                dst.pixels+static_cast<size_t>(row+y0)*dst.width+l,static_cast<size_t>(width)*4);
        const float foot=py(z.center.y), qz=std::max(1.f,u*sy);
        struct Kernel { int begin=0; std::vector<float> behind,ahead; };
        std::array<Kernel,8> kernels;
        for(int j=0;j<n;++j) {
            const auto& e=echoes[j];
            auto& kernel=kernels[j];
            kernel.begin=-static_cast<int>(std::ceil(e.width));
            const int right=static_cast<int>(std::ceil(15.f*u*sx));
            for(int i=kernel.begin;i<=right;++i) {
                const float f=static_cast<float>(i);
                kernel.behind.push_back(e.gain*smooth(-e.width,-e.width*.54f,f)*
                    (1.f-smooth(-9.f*u*sx,0.f,f)));
                kernel.ahead.push_back(e.gain*smooth(0.f,4.f*u*sx,f)*
                    (1.f-smooth(6.f*u*sx,15.f*u*sx,f)));
            }
        }
        static thread_local std::vector<float> offsetX,offsetY;
        offsetX.resize(width); offsetY.resize(width);
        for(int row=0;row<height;++row) {
            const float y=static_cast<float>(row+y0);
            const float local=(y-foot)/qz;
            const float amp=smooth(-100.f,-77.f,local)*(1.f-smooth(67.f,85.f,local));
            if (amp<.002f) continue;
            const float floor=smooth(-48.f,40.f,local);
            const float stairs=.75f+.25f*std::tanh(std::sin(local*.102f+t*3.f)*2.4f);
            std::fill(offsetX.begin(),offsetX.end(),0.f);
            std::fill(offsetY.begin(),offsetY.end(),0.f);
            for(int j=0;j<n;++j) {
                const auto& e=echoes[j]; const auto& k=kernels[j];
                const int edge=static_cast<int>(std::lround(e.x+e.sign*
                    std::sin(local*.051f+t*8.f)*6.f*u*sx))-l;
                const float bx=e.sign*u*sx*amp*(22.f+17.f*floor)*stairs;
                const float ax=-e.sign*u*sx*amp*8.f;
                const float by=u*sy*amp*(-8.f+27.f*floor), ay=-u*sy*amp*4.f;
                int q=edge+k.begin*e.sign;
                for(size_t i=0;i<k.behind.size();++i,q+=e.sign) {
                    if(q<0 || q>=width) continue;
                    offsetX[q]+=bx*k.behind[i]+ax*k.ahead[i];
                    offsetY[q]+=by*k.behind[i]+ay*k.ahead[i];
                }
            }
            auto* line=dst.pixels+static_cast<size_t>(row+y0)*dst.width+l;
            for(int col=0;col<width;++col) {
                const float dx=offsetX[col],dy=offsetY[col];
                if (std::fabs(dx)+std::fabs(dy)<.62f) continue;
                const int ix=std::clamp(col+static_cast<int>(std::lround(dx)),0,width-1);
                const int iy=std::clamp(row+static_cast<int>(std::lround(dy)),0,height-1);
                line[col]=scratch[static_cast<size_t>(iy)*width+ix];
            }
        }
    }
}

inline void draw(Gdiplus::Graphics& g, const TwinShearZone& z, const Sprites& sprites, bool front) {
    using namespace Gdiplus;
    using namespace demonTwinShear;
    const float t=z.elapsed,x=z.center.x,y=z.center.y,d=z.span/baseSpan,depth=z.span*depthRatio;
    const float open=smooth(.025f,.23f,t),fade=1.f-smooth(1.07f,duration,t);
    if (!front) {
        const float clarity=open*fade*(1.f-.40f*smooth(.39f,.82f,t));
        if (clarity<.008f) return;
        Pen trace(color(165.f*clarity,207,38,24),1.1f*d);
        for (int edge : {-1,1}) {
            const float gy=y+edge*depth;
            g.DrawLine(&trace,x-z.span,gy,x+z.span,gy);
            for (int i=-6;i<=6;++i) {
                const float gx=x+z.span*i/6.4f, r=3.2f*d;
                const PointF diamond[]={{gx-r,gy},{gx,gy-r*.54f},{gx+r,gy},{gx,gy+r*.54f}};
                g.DrawPolygon(&trace,diamond,4);
            }
        }
        return;
    }
    constexpr float trail[]={.18f,.114f,.055f,0.f},opacity[]={.11f,.21f,.42f,1.f};
    const float scale=.62f*d;
    const auto* left=sprites.fxTrack("demon_twin_shear_left");
    const auto* right=sprites.fxTrack("demon_twin_shear_right");
    for(int p=0;p<4;++p) for (const int side : {-1,1}) {
        const float at=t-trail[p];
        if (at<0.f || at>1.18f || (p<3 && at<start(side,z.facingLeft))) continue;
        const float wx=x+offset(at,z.span,side,z.facingLeft);
        const float foot=y+depth*.55f;
        const float a=opacity[p]*closing(at)*(1.f-smooth(1.21f,1.35f,t));
        const float posePhase=at+(side==(z.facingLeft?-1:1)?0.f:.018f);
        if (const auto* frames=side<0?left:right; frames && !frames->empty())
            sprite(g,frames,static_cast<int>(posePhase*fps+.5f),wx,foot,scale,54.f,222.f,a);
        else if(p==3 && a>.02f) {
            // Keep a basic readable striking edge if the asset pack is damaged.
            Pen pen(color(a*240.f*open,243,43,29),1.9f*d);
            g.DrawBezier(&pen,wx,foot-129.f*d,wx+side*10.f*d,foot-89.f*d,
                wx-side*9.f*d,foot-33.f*d,wx,foot);
        }
        if(p==3 && at>=start(side,z.facingLeft) && at<=meetTime) {
            Pen pen(color(a*153.f,238,42,29),1.1f*d);
            g.DrawLine(&pen,wx,y-depth,wx,y+depth);
        }
    }
    const float pop=smooth(meetTime,1.117f,t)*(1.f-smooth(1.139f,1.318f,t));
    if(pop>.005f) sprite(g,sprites.fxTrack("demon_twin_shear_pop"),0,x,y+depth*.09f,.62f*d,41.f,37.f,pop);
}
} // namespace dt::win::twinShearArt
