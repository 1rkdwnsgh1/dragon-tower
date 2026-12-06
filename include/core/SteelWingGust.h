#pragma once
namespace dt::steelWingGust {
inline constexpr float release = .663333f, recovery = 1.12f, travel = .73f, fxLife = 2.35f;
struct Atlas { const char* key; int w,h,cols,frames,px,py; };
inline constexpr Atlas cast{"wingcast",288,240,7,28,148,224},
    front{"gustfront",304,189,6,24,256,183}, wake{"gustwake",600,168,6,60,15,158},
    flames{"burnflames",24,28,6,6,12,25}, icon{"burnicon",22,22,2,2,11,11};
inline constexpr float fps = 24.f;
inline constexpr double burnDuration = 3.0, burnInterval = .5;
inline constexpr float attackFraction = .15f, push = 84.f, pushTime = .22f, sourceX = 47.f;
// Match the common breath body's overlap radius without moving the forward start.
inline constexpr bool touchesBody(float x, float y, float bodyRadius, float enemyRadius) {
    const float reach=bodyRadius+enemyRadius;
    return x*x+y*y<=reach*reach;
}
// Range excludes the source offset. Neither wake nor afterimages enter this test.
inline constexpr bool crossed(float along, float height, float before, float after, float r, float halfHeight) {
    return along+r>=before && along-r<=after && height<=halfHeight+r && height>=-halfHeight-r;
}
}
