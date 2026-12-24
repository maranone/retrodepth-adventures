"""One picture of many rooms, leaning left: python tools/overview.py GAME out.png [flat|3d] [width]"""
import sys,re
from PIL import Image,ImageDraw
g,out,kind=sys.argv[1:4]; W=int(sys.argv[4]) if len(sys.argv)>4 else 1900
L=re.findall(r"VIEW (\d+) (3D|FLAT)",open(f"output/{g}/check.txt").read()); T=[]
for r,k in L:
    if (k=="FLAT")!=(kind=="flat"): continue
    f=f"output/{g}/room{int(r):03d}_picture.png" if kind=="flat" else f"output/{g}/r{int(r):03d}_left.png"
    im=Image.open(f).convert("RGB"); h=110 if im.height/(1 if kind=="flat" else 2)<160 else 150; im=im.resize((im.width*h//im.height,h)); ImageDraw.Draw(im).text((3,2),r,fill=(255,255,0)); T.append(im)
x=y=rh=0; P=[]
for im in T:
    if x+im.width>W and x: x=0;y+=rh+3;rh=0
    P.append((im,x,y)); x+=im.width+3; rh=max(rh,im.height)
s=Image.new("RGB",(W,y+rh),(60,60,60))
for im,x,y in P: s.paste(im,(x,y))
s.save(out); print(len(T),s.size)
