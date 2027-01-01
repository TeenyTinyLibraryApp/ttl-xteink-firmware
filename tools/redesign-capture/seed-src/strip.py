import glob, sys
from PIL import Image, ImageDraw
fs=sorted(glob.glob(sys.argv[1]+'/frame-*.png')); out=sys.argv[2]
cols=int(sys.argv[3]) if len(sys.argv)>3 else 8
W,H=160,267
rows=(len(fs)+cols-1)//cols
s=Image.new('L',(W*cols,(H+14)*rows),255); dr=ImageDraw.Draw(s)
for i,f in enumerate(fs):
    im=Image.open(f).convert('L').resize((W,H))
    x=(i%cols)*W; y=(i//cols)*(H+14)
    s.paste(im,(x,y+14)); dr.text((x+2,y+1),f.split('-')[-1][:-4],fill=0)
s.save(out); print(len(fs))
