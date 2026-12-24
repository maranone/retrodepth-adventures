# work sheet: python tools/sci_sheet.py GAME out.png cols room...   picture with grid, zones of the game's priorities outlined with their stand row
import sys
from PIL import Image, ImageDraw
g,out,cols=sys.argv[1],sys.argv[2],int(sys.argv[3]); rs=sys.argv[4:]; S=3; tiles=[]
for r in rs:
    b=f'output/{g}/room{int(r):03d}'; im=Image.open(b+'_clean.png').convert('RGB'); w,h=im.size; z=(Image.open(b+'_prio.png').convert('L') if __import__('os').path.exists(b+'_prio.png') else Image.new('L',(w,h))).load(); im=im.resize((w*S,h*S),0); d=ImageDraw.Draw(im)
    for x in range(0,w,20): d.line((x*S,0,x*S,h*S),fill=(255,255,255) if x%100==0 else (120,120,120))
    for y in range(0,h,20): d.line((0,y*S,w*S,y*S),fill=(255,255,255) if y%100==0 else (120,120,120))
    seen=set()
    for y in range(h):
        for x in range(w):
            v=z[x,y]
            if v and (x+1<w and z[x+1,y]!=v or x and z[x-1,y]!=v): d.rectangle((x*S,y*S,x*S+1,y*S+2),fill=(255,0,255))
            if v and (y+1<h and z[x,y+1]!=v or y and z[x,y-1]!=v): d.rectangle((x*S,y*S,x*S+2,y*S+1),fill=(255,0,255))
            if v and x%46==23 and y%26==13: d.text((x*S,y*S),str(v),fill=(255,255,0),stroke_width=1,stroke_fill=(0,0,0))
    for x in range(0,w,40): d.text((x*S+2,0),str(x),fill=(0,255,255),stroke_width=1,stroke_fill=(0,0,0))
    for y in range(20,h,20): d.text((1,y*S-5),str(y),fill=(0,255,255),stroke_width=1,stroke_fill=(0,0,0))
    d.text((w*S//2,8),'ROOM '+r,fill=(255,80,80),stroke_width=2,stroke_fill=(0,0,0)); tiles.append(im)
W,H=max(t.width for t in tiles)+6,max(t.height for t in tiles)+6; o=Image.new('RGB',(W*cols,H*((len(tiles)+cols-1)//cols)),(40,40,40))
for i,t in enumerate(tiles): o.paste(t,(i%cols*W,i//cols*H))
o.save(out)
