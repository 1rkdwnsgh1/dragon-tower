"""Bake swappable overhead biomes; all tiles share terrain coordinates and light direction."""
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

N = 544
r = np.random.default_rng(65921)
Y, X = np.mgrid[:N, :N].astype(np.float32)
x, y = (X-N/2)/(N/2), (Y-N/2)/(N/2)
rad = np.hypot(x,y)
ang = np.arctan2(y,x)
def noise(f):
    a = Image.fromarray(r.integers(0,256,(f,f),dtype=np.uint8))
    return np.asarray(a.resize((N,N),Image.Resampling.BICUBIC)).astype(np.float32)/255.0-.5
a,b,c,d,e,f = (noise(z) for z in (5,9,17,36,90,220))
mount = .4*a+.38*b+.18*c+.1*d
h = .46*a+.32*b+.19*c+.105*d+.045*e+.018*f
# Break up the outer plate into ridges, with lower terrain in the center and along irregular radial routes.
route = np.abs(np.sin(4*ang-1.4+ .8*a+.18*np.sin(rad*11)))
tracks = np.exp(-(route/(.15+.065*(1-rad)))**2) * (rad>.11)
edge = np.clip((rad-.69)*3,0,1)
h = h+.13*edge - .035*tracks
cliff = np.clip((np.abs(np.sin(h*70))-.83)*3,0,1)*edge
gy,gx=np.gradient(h*3.7)
shade=np.clip((-gx-gy)*13,-.29,.30)
# Faint, irregular colored ravines in all biomes; no straight pie slices in the terrain.
val = .58*b+.29*c+.11*d+.043*e + .02*np.sin(11*x+4*y)
rav = np.exp(-(val/.014)**2)*(0.5+0.5*np.clip((mount+.09)*7,0,1))
val2 = .8*a+.44*c+.17*d+.05*e
rav2 = np.exp(-(val2/.016)**2)
base = np.clip(h*.85+shade-.09*cliff + .025*f,-.46,.50)
pal = [
 ((59,64,66),(139,133,105),(125,111,89)), # unoccupied stone and grass
 ((52,45,41),(128,92,62),(242,107,37)),   # steel / magma
 ((59,36,44),(122,65,59),(198,47,53)),   # demon
 ((43,62,61),(111,129,120),(91,166,147)), # revenant
 ((40,48,60),(97,111,140),(112,105,166)), # shadow
]
atlas = Image.new("RGB",(N*len(pal),N))
for i,(dark,mid,accent) in enumerate(pal):
    rgb = np.array(dark)[None,None,:] + (np.clip((base+.29)*1.32,0,.92))[...,None]*(np.array(mid)-dark)
    # Dark outer escarpment gives the theater a continuous natural silhouette.
    rimDist=rad-.955+.034*a+.018*c
    rim=(np.clip((rimDist+.028)*12,0,.48)+.065*edge)[...,None]
    rgb *= 1-rim
    channels=(rav if i in (1,3) else rav2)*np.clip((rad-.22)*2.8,0,1)*(1-.62*tracks)
    gain=[.035,.42,.29,.13,.17][i]
    rgb=rgb*(1-gain*channels[...,None])+np.array(accent)*gain*channels[...,None]
    rgb+=tracks[...,None]*np.array([17,15,12])*(.55+2*abs(c))[...,None]
    rgb+=np.exp(-((rad-.24)/.22)**2)[...,None]*np.array([9,8,4])
    im=Image.fromarray(np.uint8(np.clip(rgb,0,255)))
    # Distant groups of basalt outcrops, shrines, dead copses or pale exposed bones.
    detail=Image.new("RGBA",(N,N))
    draw=ImageDraw.Draw(detail)
    rng=np.random.default_rng(5652+i*91)
    for j in range(1400):
        u,v=rng.uniform(.055,.945,2)
        xx,yy=int(u*N),int(v*N)
        if not (.32<rad[yy,xx]<.93) or tracks[yy,xx]>.28: continue
        if (c[yy,xx]+d[yy,xx]*.36)<-.012: continue
        m=rng.uniform(1.1,3.6)*(1.24 if j%12==0 else 1)
        px=np.array(im.getpixel((xx,yy)),dtype=float)
        stone=tuple(np.uint8(np.clip(px+np.array([24,21,16])+rng.uniform(-8,10),0,255)))
        if i==3 and j%11==0:
            draw.line([(xx-m,yy+m),(xx+m,yy-m*.6)],fill=(154,149,119,165),width=1)
            draw.ellipse((xx-m-1,yy+m-1,xx-m+1,yy+m+1),fill=(135,135,116,142))
        elif i in (0,4) and j%2==0:
            draw.line([(xx+1,yy+1),(xx+m*1.75,yy+m*1.05)],fill=(16,22,25,115),width=2)
            draw.polygon([(xx,yy-m*1.65),(xx+m*.63,yy+m*.38),(xx-m*.70,yy+m*.58)],fill=(*stone,124))
        else:
            draw.polygon([(xx,yy),(xx+m*.55,yy-m*.9),(xx+m*2,yy+m*.66),(xx+m*.55,yy+m*1.1)],fill=(15,16,19,100))
            draw.polygon([(xx-m*.8,yy+m*.35),(xx-m*.45,yy-m*.75),(xx+m*.55,yy-m*.90),(xx+m*.86,yy)],fill=(*stone,159))
    im=Image.alpha_composite(im.convert("RGBA"),detail).convert("RGB")
    atlas.paste(im,(i*N,0))
target=Path("assets/ui/legion_biome_atlas.png")
target.parent.mkdir(exist_ok=True,parents=True)
atlas.save(target,optimize=True)
print(target, target.stat().st_size)
