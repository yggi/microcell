# Draws the calls tools/fifth_face/sim prints into a 1280 x 720 PNG, as the Tab5 shows them.
import sys
from PIL import Image, ImageDraw, ImageFont
def rgb(c):
    c=int(c); return (((c>>11)&31)*255//31, ((c>>5)&63)*255//63, (c&31)*255//31)
img=Image.new('RGB',(1280,720),(8,8,16)); d=ImageDraw.Draw(img)
d.rectangle([0,0,1280,56],fill=(16,20,24)); 
fonts={}
def font(px):
    if px not in fonts:
        try: fonts[px]=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',px)
        except: fonts[px]=ImageFont.load_default()
    return fonts[px]
for line in open(sys.argv[1]):
    if '\t' in line: head,text=line.rstrip('\n').split('\t',1)
    else: head,text=line.strip(),''
    p=head.split(); k=p[0]; a=[float(x) for x in p[1:]]
    if k in ('rect','rrect','orrect','orect') and (a[2]<1 or a[3]<1): continue
    if k=='rect': d.rectangle([a[0],a[1],a[0]+a[2]-1,a[1]+a[3]-1],fill=rgb(a[4]))
    elif k=='rrect': d.rounded_rectangle([a[0],a[1],a[0]+a[2]-1,a[1]+a[3]-1],radius=a[4],fill=rgb(a[5]))
    elif k=='orrect': d.rounded_rectangle([a[0],a[1],a[0]+a[2]-1,a[1]+a[3]-1],radius=a[4],outline=rgb(a[5]))
    elif k=='orect': d.rectangle([a[0],a[1],a[0]+a[2]-1,a[1]+a[3]-1],outline=rgb(a[4]))
    elif k=='tri': d.polygon([(a[0],a[1]),(a[2],a[3]),(a[4],a[5])],fill=rgb(a[6]))
    elif k=='wline': d.line([(a[0],a[1]),(a[2],a[3])],fill=rgb(a[5]),width=max(1,int(round(a[4]*2))))
    elif k=='circle': d.ellipse([a[0]-a[2],a[1]-a[2],a[0]+a[2],a[1]+a[2]],fill=rgb(a[3]))
    elif k=='ocircle': d.ellipse([a[0]-a[2],a[1]-a[2],a[0]+a[2],a[1]+a[2]],outline=rgb(a[3]))
    elif k=='arc':
        x,y,r0,r1,a0,a1,c=a; d.arc([x-r0,y-r0,x+r0,y+r0],a0,a1,fill=rgb(c),width=int(r0-r1))
    elif k=='text':
        x,y,px,datum,c=a; f=font(int(px)); w=d.textlength(text,font=f)
        anchor={0:'lt',1:'lm',2:'mm',3:'rm',4:'mb',5:'rb',6:'mt',7:'rt',8:'lb'}[int(datum)]
        d.text((x,y),text,font=f,fill=rgb(c),anchor=anchor)
d.text((24,28),"fifth",font=font(24),fill=(238,238,238),anchor='lm')
img.save(sys.argv[2])
