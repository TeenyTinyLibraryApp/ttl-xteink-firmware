import glob, sys
from PIL import Image, ImageDraw
d, out = sys.argv[1], sys.argv[2]
fs=sorted(glob.glob(d+'/frame-*.ppm'))
ims=[Image.open(f).convert('L').transpose(Image.Transpose.ROTATE_270) for f in fs]
W,H=120,200
s=Image.new('L',(W*len(ims),H+14),255); dr=ImageDraw.Draw(s)
for i,im in enumerate(ims):
    s.paste(im.resize((W,H)),(i*W,14)); dr.text((i*W+2,1),str(i),fill=0)
s.save(out); print(len(ims))
