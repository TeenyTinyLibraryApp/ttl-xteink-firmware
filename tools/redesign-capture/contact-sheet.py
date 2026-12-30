import sys,glob,os
from PIL import Image,ImageDraw,ImageFont
d,out=sys.argv[1],sys.argv[2]; cols=int(sys.argv[3]) if len(sys.argv)>3 else 6
fs=sorted(glob.glob(os.path.join(d,'[0-9]*.png')))
tw,th,lab=240,400,34
rows=(len(fs)+cols-1)//cols
S=Image.new('RGB',(cols*tw,rows*(th+lab)),'white'); D=ImageDraw.Draw(S)
try: F=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',18)
except: F=ImageFont.load_default()
for i,f in enumerate(fs):
  im=Image.open(f).convert('RGB'); im.thumbnail((tw-8,th-8))
  x=(i%cols)*tw; y=(i//cols)*(th+lab)
  S.paste(im,(x+4,y+4)); D.rectangle([x+2,y+2,x+tw-2,y+th+lab-2],outline='gray')
  D.text((x+6,y+th+4),os.path.basename(f)[:-4],fill='black',font=F)
S.save(out); print(out,len(fs),S.size)
