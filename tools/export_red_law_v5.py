
from pathlib import Path
import io, json, sys, zipfile
from PIL import Image
out=Path('assets/dragons/demon/red_law_v5'); out.mkdir(exist_ok=True)
p=Path(sys.argv[1])
with zipfile.ZipFile(p) as z:
 tname=next(n for n in z.namelist() if n.endswith('timeline.json'))
 home=tname.rsplit('/',1)[0]+'/'
 j=json.loads(z.read(tname))
 assert j['frame_count']==88 and j['canvas']==[960,544] and j['floor_pivot']==[480,358]
 defs={l['id']:l for l in j['layers']}
 pages={n:Image.open(io.BytesIO(z.read(home+n))).convert('RGBA') for n in {f for l in j['layers'] if l['id']!='caster' for f in l['pages']}}
 orders=[['seal','wind_back','lightning_back','charge','domes','burst_ground','gems_back','impact_glint'],['wind_front','lightning_front','burst_front','gems_front','motes']]
 allrows=[]; names=[]
 for side,order in zip(('rear','front'),orders):
  rows=[None]*88; imlist=[]
  for f in range(88):
   b=Image.new('RGBA',(960,544))
   for n in order:
    l=defs[n]; v=l['frames'][f]
    if not v:continue
    x,y,w,h=v['rect']; bitmap=pages[l['pages'][v['page']]]
    b.alpha_composite(bitmap.crop((x,y,x+w,y+h)),tuple(v['offset']))
   b=b.resize((576,326),Image.Resampling.LANCZOS)
   box=b.getchannel('A').getbbox()
   if box:imlist.append((f,*box[:2],b.crop(box)))
  imlist.sort(key=lambda v:-v[3].height); atlas=None; mx=my=x=y=rh=0
  for f,ox,oy,b in imlist:
   w,h=b.size
   if atlas is not None and x+w+2>2048:x=2;y+=rh+4;rh=0
   if atlas is None or y+h+2>2048:
    if atlas is not None:atlas.crop((0,0,mx+2,my+2)).save(out/(names[-1]+'.png'),compress_level=6)
    names.append(side+str(len(names)));atlas=Image.new('RGBA',(2048,2048)); x=y=2;mx=my=rh=0
   atlas.paste(b,(x,y));rows[f]=(len(names)-1,x,y,w,h,ox,oy)
   mx=max(mx,x+w);my=max(my,y+h);rh=max(rh,h);x+=w+4
  assert atlas is not None
  atlas.crop((0,0,mx+2,my+2)).save(out/(names[-1]+'.png'),compress_level=6)
  allrows.append(rows)
assert len(names)<10 and all(x is not None for x in [allrows[0][20],allrows[1][65]])
header=['// Generated from the approved Red Law V5 effects. 20 fps; no actors.', 'struct Cell { int page, sx, sy, w, h, x, y; };', 'inline constexpr const char* pages[] = {'+', '.join('"'+x+'"' for x in names)+'};']
for i,side in enumerate(('rear','front')):
 header+=['inline constexpr Cell '+side+'[88] = {']+['    {'+','.join(map(str,q or (-1,0,0,0,0,0,0)))+'},' for q in allrows[i]]+['};']
Path('src/win/DemonRedLawFrames.inl').write_text('\n'.join(header)+'\n',encoding='utf-8')
print('RED_LAW_ATLAS_PAGES',len(names),'ACTIVE_REAR_FRONT_FRAMES',[sum(q is not None for q in v) for v in allrows])
