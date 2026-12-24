"""Contact sheet: python tools/sheet.py out.png cols scale files..."""
import sys
from PIL import Image
out,cols,sc=sys.argv[1],int(sys.argv[2]),float(sys.argv[3]); im=[Image.open(f).convert('RGB') for f in sys.argv[4:]]
im=[i.resize((int(i.width*sc),int(i.height*sc)),0) for i in im]
rows=[im[i:i+cols] for i in range(0,len(im),cols)]
W=max(sum(i.width+4 for i in r) for r in rows);H=sum(max(i.height for i in r)+4 for r in rows)
s=Image.new('RGB',(W,H),(40,40,40));y=0
for r in rows:
    x=0
    for i in r: s.paste(i,(x,y));x+=i.width+4
    y+=max(i.height for i in r)+4
s.save(out)
