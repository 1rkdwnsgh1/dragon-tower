#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include "WinCommon.h"
#include "core/LegionDefense.h"

namespace dt::win::legionBoundary {

inline float smooth(float x) {
    x=std::clamp(x,0.f,1.f);
    return x*x*(3.f-2.f*x);
}
inline uint32_t hash(uint32_t v) {
    v=(v^(v>>16))*0x7feb352du;
    v=(v^(v>>15))*0x846ca68bu;
    return v^(v>>16);
}
inline float random(int i,unsigned seed) {
    return (hash(static_cast<uint32_t>(i)^seed)&1023u)/1023.f;
}
inline float noise(float at,unsigned seed) {
    const int i=static_cast<int>(std::floor(at));
    const float u=smooth(at-i),a=random(i,seed);
    return a+(random(i+1,seed)-a)*u;
}

// Width, rock-slippage and colour pockets follow one immutable fracture path.
struct Seam {
    float at,halfWidth,silhouette,exposure,tint,branch,branchDepth,facet;
};
inline Seam fracture(float along,bool vertical) {
    const unsigned seed=vertical?977u:143u;
    const float edges=along*.047f;
    const int start=static_cast<int>(std::floor(edges));
    const float a=random(start,seed),b=random(start+1,seed);
    const float rag=(noise(along*.007f,seed+9)-.5f)*54.f+
                    (a+(b-a)*(edges-start)-.5f)*31.f+
                    (noise(along*.161f,seed+4)-.5f)*8.f;
    const float swell=noise(along*.017f,seed+3);
    // Vertical rifts flare at the horizon; east and west have wide but less abrupt banks.
    const float away=std::abs(along);
    const float flare=smooth((away-132.f)/(vertical?226.f:620.f));
    const float width=(vertical?25.f:32.f)+(vertical?47.f:11.f)*flare+
                      14.f*swell+9.f*noise(along*.069f,seed+15);
    const float end=vertical?385.f:884.f;
    const float taper=smooth((away-(vertical?69.f:60.f))/(vertical?68.f:99.f))*
                     smooth((end-away)/(vertical?24.f:63.f));
    const float exposure=smooth((noise(along*.040f,seed+21)*.82f+
                                 noise(along*.112f,seed+13)*.18f-.33f)/.37f);
    const float fork=along*.0081f+.51f;
    const int plate=static_cast<int>(std::floor(fork));
    const float grown=std::clamp((fork-plate-.12f)/.57f,0.f,1.f);
    const float branchSign=random(plate,seed+19)<.51f?-1.f:1.f;
    const float branch=branchSign*grown*(width+13.f+16.f*random(plate,seed+31));
    const float branchDepth=(random(plate,seed+29)>.26f?1.f:0.f)*(1.f-smooth((grown-.60f)/.40f));
    return {rag,width,taper,exposure,smooth((noise(along*.022f,seed+27)-.24f)/.55f),
            branch,branchDepth,random(start,seed+33)};
}
// BGR, matching the surrounding Steel, Demon, Wraith and Shadow terrains.
inline constexpr float pigment[5][3]={{92,165,211},{37,134,255},{53,56,255},
                                       {198,244,80},{251,116,208}};
struct Sample {
    float cut=0.f,wall=0.f,lip=0.f,glow=0.f,lipDark=0.f,variation=0.f,flare=0.f,pool=0.f,depth=0.f;
    int left=0,right=0;
    float reflected=0.f,caustics=0.f;
};
inline Sample shade(const Seam& seam,float cross,float along,float roadDistance,
                    int first,int second,unsigned grain,bool vertical) {
    if(seam.silhouette<.003f || roadDistance<43.f) return {};
    const float strength=seam.silhouette*smooth((roadDistance-43.f)/25.f);
    const float width=seam.halfWidth*(.27f+.73f*strength);
    const float offset=cross-seam.at;
    const float d=std::abs(offset);
    if(d>width+39.f) return {};
    const float grain01=(hash(grain)&255u)/255.f;
    const float j=(grain01-.5f)*2.35f;
    // The far wall exposes broad oblique layers; the closer edge is chipped and mostly in shadow.
    const float bevel=offset<0.f?1.10f+.14f*seam.facet:.79f+.14f*seam.facet;
    const float u=(offset+j)/(width*bevel);
    const float v=std::abs(u);
    const float opening=1.f-smooth((v-.84f)/.20f);
    const float inner=(1.f-smooth(std::abs(u+(vertical?.46f:.62f))/.64f))*opening;
    const float stratumScale=along*.095f+offset*.56f+.46f*seam.facet;
    const float stratumFract=stratumScale-std::floor(stratumScale);
    const float stratum=(.45f+.55f*smooth((stratumFract-.12f)/.38f))*(.63f+.37f*grain01);
    const float rim=(1.f-smooth(std::abs(v-1.01f)/(.11f+.17f*grain01)))*strength;
    const float branch=(1.f-smooth((std::abs(offset-seam.branch+j*.92f)-.68f)/2.65f))*
                       seam.branchDepth*.56f;
    const float beam=(1.f-smooth(std::abs(u+(vertical?.31f:.39f))/.28f))*opening;
    const float core=(1.f-smooth(std::abs(u+(vertical?.31f:.39f))/.079f))*opening;
    const float pulse=.08f+.92f*seam.exposure;
    const float talus=offset>0.f && v>1.f && v<1.53f?
        (1.f-smooth((v-1.f)/.53f))*grain01*grain01*seam.facet*strength*.37f:0.f;
    // Saturate the bed across its width, while retaining enough dark cut and exposed strata to read depth.
    const float liquidLimit=.54f+.055f*std::sin(along*.051f+.61f)+.05f*seam.facet;
    const float filled=1.f-smooth((std::abs(u-.15f)-liquidLimit)/.18f);
    const float depth=.33f+.39f*(1.f-smooth(std::abs(u-.21f)/.85f))+
        .12f*std::sin(along*.061f+u*4.7f)+.06f*grain01;
    // A broken warm bounce on the rock keeps the slit dimensional, rather than painting a halo
    // over both sectors. Alternating shallow bands read as refracted light through liquid.
    const float bounced=smooth((v-.67f)/.35f)*(1.f-smooth((v-1.01f)/.78f))*
                        strength*(.32f+.68f*pulse)*(offset<0.f?1.f:.57f);
    const float lattice=std::sin(along*.125f+u*9.f)+.56f*std::sin(along*.069f-u*13.f);
    const float caustic=(1.f-smooth((std::abs(lattice)-.08f)/.42f))*
                         filled*opening*strength*(.23f+.77f*pulse);
    return {std::max(opening,branch)*strength,inner*strength*stratum,
            .53f*rim*(offset<0.f?.32f+.68f*seam.facet:.28f)+talus,
            (1.f-smooth((d-width*.25f)/(width+28.f)))*strength*pulse,
            rim*(offset>0.f?.68f:.32f),seam.tint,
            (beam*.53f+core*.37f)*pulse*strength,filled*opening*strength*.91f,depth,first,second,bounced,caustic};
}
inline float apply(const Sample& s,int ch,float surface) {
    const float c=pigment[s.left][ch]*(1.f-s.variation)+pigment[s.right][ch]*s.variation;
    const float rock=surface*(1.f-.94f*s.cut)+2.f*s.cut;
    const float light=c*(.12f*s.glow+.12f*s.wall)+
                     (.43f*surface+9.f)*s.wall+(9.f+surface*.17f)*s.lip;
    constexpr float goldenFoam[3]={149.f,229.f,255.f};
    constexpr float deepGold[3]={16.f,49.f,103.f},litGold[3]={42.f,137.f,204.f};
    const float energy=(goldenFoam[ch]*.92f+c*.08f)*(.31f*s.flare+.058f*s.glow);
    const float bank=rock*(1.f-.38f*s.lipDark)+light;
    const float basin=deepGold[ch]+(litGold[ch]-deepGold[ch])*s.depth;
    constexpr float warmBounce[3]={42.f,124.f,202.f};
    constexpr float refractedGold[3]={76.f,171.f,221.f};
    return bank*(1.f-s.pool)+basin*s.pool+energy+
           warmBounce[ch]*(.31f*s.reflected)+refractedGold[ch]*(.19f*s.caustics);
}

class Vents {
    static constexpr int frames=96;
    using Bitmap=Gdiplus::Bitmap;
    std::array<std::unique_ptr<Bitmap>,frames> sheets_{},north_{},south_{};

    Bitmap* makeFrame(int f) {
        using namespace Gdiplus;
        constexpr int w=64,h=52;
        auto tile=std::make_unique<Bitmap>(w,h,PixelFormat32bppPARGB);
        if(tile->GetLastStatus()!=Ok) return nullptr;
        Gdiplus::Rect r(0,0,w,h);
        BitmapData bits{};
        if(tile->LockBits(&r,ImageLockModeWrite,PixelFormat32bppPARGB,&bits)!=Ok) return nullptr;
        const float phase=(f+.5f)*6.2831853f/frames;
        for(int x=0;x<w;++x) {
            const float u=(x+.5f)/w;
            const float taper=smooth(u/.21f)*smooth((1.f-u)/.19f);
            const float primary=std::sin(u*9.3f-phase);
            const float surge=smooth((primary+.12f)/1.1f);
            const float crest=.39f+.23f*surge+
                              .047f*std::sin(u*18.1f-phase*2.f+.63f);
            const float wake=.32f+.11f*std::sin(u*7.2f-phase+.94f)+
                             .043f*std::cos(u*15.f+phase*2.f);
            const float foamBreak=.52f+.48f*smooth((noise(u*13.5f,513)-.30f)/.52f);
            const float spray=crest+.084f+.055f*std::sin(u*12.4f-phase*2.f-1.4f);
            const float rag=.75f+.25f*noise(u*10.f,273);
            const float crossWake=.28f+.12f*std::sin(u*11.f-phase*1.0f+.35f)+
                                  .023f*std::sin(u*20.f+phase*2.f);
            const float haloHeight=crest+.040f;
            // Discrete, staggered amber droplets. Seeded phase gives rise, a slow turn, then fall
            // with no randomness between frames and no extra runtime particle draws.
            struct Droplet {float x,y,power,squash;};
            std::array<Droplet,5> drop{};
            for(int d=0;d<static_cast<int>(drop.size());++d) {
                const float r=static_cast<float>(d);
                const float life=std::fmod((f+.5f)/frames*(d==2?2.f:1.f)+.26f*r+.13f,1.f);
                const float intensity=smooth(life/.19f)*(1.f-smooth((life-.53f)/.47f));
                drop[d]={.18f+.16f*r+.043f*std::sin(life*3.14f+r),
                    .54f+(.30f+.02f*std::sin(r))*4.f*life*(1.f-life)+.021f*std::sin(r*2.f),
                    intensity*(.68f+.32f*random(d,677u)),.71f+.39f*random(d,379u)};
            }
            for(int y=0;y<h;++y) {
                const float height=1.f-(y+.5f)/h;
                auto* px=static_cast<BYTE*>(bits.Scan0)+y*bits.Stride+x*4;
                const auto ridge=[&](float at,float width) {
                    return 1.f-smooth(std::abs(height-at)/width);
                };
                // Far to near: warm vapor, luminous volume, under-surface interference,
                // hot overflow/foam, and the pinpoints above it. Bake the stack into one tile.
                float col[4]={};
                const auto over=[&](float b,float g,float r,float a) {
                    a=std::clamp(a,0.f,.88f);
                    const float remain=1.f-a;
                    col[0]=b*a+col[0]*remain;col[1]=g*a+col[1]*remain;
                    col[2]=r*a+col[2]*remain;col[3]=a+col[3]*remain;
                };
                const float envelope=taper*rag*smooth(height/.095f);
                const float filled=(1.f-smooth((height-crest+.026f)/.065f))*smooth(height/.25f);
                const float glow=ridge(haloHeight,.24f)*(.09f+.18f*surge);
                const float hang=ridge(spray,.105f)*.12f*surge*foamBreak;
                over(65.f,160.f,255.f,(glow+hang)*envelope);
                const float volume=filled*(.15f+.16f*surge+.09f*ridge(wake,.19f));
                over(43.f,150.f,238.f,volume*envelope);
                const float crossing=(1.f-smooth(std::abs(crossWake-wake)/.15f));
                const float ripple=(.19f*ridge(wake,.048f)+.15f*ridge(crossWake,.036f))*
                                    (.37f+.63f*crossing)*filled;
                over(125.f,214.f,253.f,ripple*envelope);
                const float shoulder=ridge(crest-.061f,.11f)*(.12f+.16f*surge);
                const float crestBreak=.45f+.55f*smooth((noise(u*22.f+1.32f*std::sin(phase),791)-.23f)/.52f);
                const float cap=ridge(crest,.037f)*(.32f+.47f*surge)*foamBreak*crestBreak;
                const float nearSpill=ridge(crest+.063f,.060f)*.12f*surge*
                      smooth((std::sin(u*25.f-phase*2.f)-.06f)/.9f);
                over(102.f,191.f,255.f,(shoulder+nearSpill)*envelope);
                over(184.f,236.f,255.f,cap*envelope);
                float points=0.f,afterglow=0.f;
                for(const auto& d:drop) {
                    const float dx=(u-d.x)*64.f,dy=(height-d.y)*52.f*d.squash;
                    const float dist=dx*dx+dy*dy;
                    points=std::max(points,d.power*(1.f-smooth((dist-.12f)/2.35f)));
                    afterglow=std::max(afterglow,d.power*(1.f-smooth(dist/12.f)));
                }
                over(70.f,179.f,255.f,afterglow*.24f);
                over(197.f,246.f,255.f,points*.82f);
                for(int ch=0;ch<3;++ch) px[ch]=static_cast<BYTE>(std::clamp(col[ch]+.5f,0.f,255.f));
                px[3]=static_cast<BYTE>(std::clamp(col[3]*255.f+.5f,0.f,255.f));
            }
        }
        tile->UnlockBits(&bits);
        return tile.release();
    }
public:
    void reset() {sheets_={};north_={};south_={};}
    void prepare() {
        // Only small baked tiles; no frame allocations or full-screen transparent layers during battle.
        using namespace Gdiplus;
        for(int f=0;f<frames;++f) {
            if(!sheets_[f]) sheets_[f].reset(makeFrame(f));
            if(!sheets_[f]) continue;
            for(bool north:{false,true}) {
                auto& rotated=north?north_[f]:south_[f];
                if(rotated) continue;
                auto* base=sheets_[f].get();
                rotated.reset(base->Clone(0,0,static_cast<int>(base->GetWidth()),
                    static_cast<int>(base->GetHeight()),PixelFormat32bppPARGB));
                if(rotated && rotated->RotateFlip(north?Rotate90FlipY:Rotate90FlipNone)!=Ok) rotated.reset();
            }
        }
    }
    template<class Billboard> void paint(float time,const Billboard& blit) {
        struct Vent {float along,lag,period,width,height;bool vertical;};
        constexpr Vent mouths[]={{-703,.14f,3.62f,196.f,102.f,false},
            {-522,.34f,3.28f,214.f,112.f,false},{-346,.48f,4.19f,210.f,99.f,false},
            {-205,.65f,3.47f,133.f,74.f,false},{207,.19f,4.01f,142.f,78.f,false},
            {350,.42f,3.49f,214.f,104.f,false},{524,.67f,3.85f,224.f,110.f,false},
            {708,.85f,4.30f,205.f,111.f,false},{-290,.22f,3.97f,119.f,73.f,true},
            {-198,.56f,3.53f,98.f,90.f,true},{184,.58f,4.17f,94.f,89.f,true},
            {282,.82f,3.78f,128.f,103.f,true}};
        for(const auto& v:mouths) {
            const auto s=fracture(v.along,v.vertical);
            const float t=std::fmod(time/v.period+v.lag,1.f);
            const int f=std::clamp(static_cast<int>(t*frames),0,frames-1);
            const float x=LegionDefense::center.x+(v.vertical?s.at:v.along);
            const float y=LegionDefense::center.y+(v.vertical?v.along:s.at);
            if(!v.vertical) {
                if(auto* tile=sheets_[f].get())
                    blit(*tile,x-v.width*.5f,y-v.height*.86f,v.width,v.height);
            } else {
                // Propagate away from the anchor on both north/south cuts, not across the slit.
                if(auto* tile=(v.along<0.f?north_[f]:south_[f]).get())
                    blit(*tile,x-v.height*.62f,y-v.width*.5f,v.height,v.width);
            }
        }
    }
};

} // namespace dt::win::legionBoundary
