"""Draws the UI icons (white on transparent) and the XMB icon/background."""
import math, os
from PIL import Image, ImageDraw, ImageFilter
OUT = os.path.join(os.path.dirname(__file__), '..', 'assets')
S = 4  # supersample

def canvas(n=24):
    im = Image.new('RGBA', (n*S, n*S), (0,0,0,0)); return im, ImageDraw.Draw(im)
def save(im, name, n=24):
    im.resize((n, n), Image.LANCZOS).save(os.path.join(OUT, name + '.png'))
def P(*pts): return [(x*S, y*S) for x, y in pts]
W = (255,255,255,255)

im,d = canvas(); d.polygon(P((7,4),(20,12),(7,20)), fill=W); save(im,'play')
im,d = canvas(); d.rounded_rectangle(P((6,4),(10,20)), radius=S, fill=W); d.rounded_rectangle(P((14,4),(18,20)), radius=S, fill=W); save(im,'pause')
im,d = canvas(); d.polygon(P((5,5),(16,12),(5,19)), fill=W); d.rounded_rectangle(P((16,5),(19,19)), radius=S, fill=W); save(im,'next')
im,d = canvas(); d.polygon(P((19,5),(8,12),(19,19)), fill=W); d.rounded_rectangle(P((5,5),(8,19)), radius=S, fill=W); save(im,'prev')
# shuffle: two crossing arrows
im,d = canvas(); w=2*S
d.line(P((3,7),(8,7),(15,17),(19,17)), fill=W, width=w, joint='curve'); d.line(P((3,17),(8,17),(15,7),(19,7)), fill=W, width=w, joint='curve')
d.polygon(P((18,4),(22,7),(18,10)), fill=W); d.polygon(P((18,14),(22,17),(18,20)), fill=W); save(im,'shuffle')
def repeat(one):
    im,d = canvas(); w=2*S
    d.rounded_rectangle(P((4,7),(20,17)), radius=3*S, outline=W, width=w)
    d.rectangle(P((10,4),(14,9)), fill=(0,0,0,0)); d.polygon(P((10,4),(14,7),(10,10)), fill=W)
    if one:
        d.rectangle(P((9,10),(15,14)), fill=(0,0,0,0)); d.ellipse(P((8,8),(16,16)), fill=W)
        d.line(P((12,10),(12,14)), fill=(0,0,0,0), width=int(1.6*S))
    return im
save(repeat(False),'repeat')
def heart(fill):
    im,d = canvas(); pts=[]
    for k in range(200):
        t=2*math.pi*k/200; x=16*math.sin(t)**3; y=13*math.cos(t)-5*math.cos(2*t)-2*math.cos(3*t)-math.cos(4*t)
        pts.append((12+x*0.58, 11.5-y*0.58))
    if fill: d.polygon(P(*pts), fill=W)
    else: d.line(P(*pts+[pts[0]]), fill=W, width=int(1.8*S), joint='curve')
    return im
save(heart(True),'heart_fill'); save(heart(False),'heart')
im,d = canvas(); d.polygon(P((3,11),(12,3),(21,11)), fill=W); d.rectangle(P((6,10),(18,20)), fill=W); d.rectangle(P((10,14),(14,20)), fill=(0,0,0,0)); save(im,'home')
im,d = canvas(); d.ellipse(P((3,3),(16,16)), outline=W, width=int(2.4*S)); d.line(P((14,14),(21,21)), fill=W, width=int(2.6*S)); save(im,'search')
im,d = canvas(); w=int(2.2*S)
d.line(P((5,3),(5,21)), fill=W, width=w); d.line(P((10,3),(10,21)), fill=W, width=w); d.line(P((14,4),(20,20)), fill=W, width=w); save(im,'library')
im,d = canvas(); d.line(P((15,4),(7,12),(15,20)), fill=W, width=int(2.4*S), joint='curve'); save(im,'back')
im,d = canvas(); d.ellipse(P((4,14),(11,20)), fill=W); d.rectangle(P((9,4),(11,17)), fill=W); d.polygon(P((9,4),(19,2),(19,7),(11,9)), fill=W)
d.ellipse(P((13,12),(20,18)), fill=W); d.rectangle(P((18,3),(20,15)), fill=W); save(im,'note')
im,d = canvas(); d.line(P((7,12),(17,12)), fill=W, width=int(2.4*S)); d.line(P((12,7),(12,17)), fill=W, width=int(2.4*S)); save(im,'plus')
# settings gear
im,d = canvas(); cx=cy=12*S
for k in range(8):
    a=k*math.pi/4; w=2.2*S; r0=6.5*S; r1=10.5*S
    pts=[(cx+math.cos(a+s1)*r, cy+math.sin(a+s1)*r) for r,s1 in ((r0,-0.32),(r1,-0.2),(r1,0.2),(r0,0.32))]
    d.polygon(pts, fill=W)
d.ellipse(P((4.5,4.5),(19.5,19.5)), fill=W); d.ellipse(P((8.8,8.8),(15.2,15.2)), fill=(0,0,0,0)); save(im,'gear')
# PSP face buttons
im,d = canvas(); w=int(2.4*S); d.line(P((6,6),(18,18)), fill=W, width=w); d.line(P((18,6),(6,18)), fill=W, width=w); save(im,'btn_x')
im,d = canvas(); d.ellipse(P((4,4),(20,20)), outline=W, width=int(2.4*S)); save(im,'btn_o')
im,d = canvas(); d.rectangle(P((5,5),(19,19)), outline=W, width=int(2.4*S)); save(im,'btn_sq')
im,d = canvas(); d.line(P((12,4),(21,19),(3,19),(12,4)), fill=W, width=int(2.4*S), joint='curve'); save(im,'btn_tri')
# circle used for rounded corners / round buttons / avatars mask
im = Image.new('RGBA',(64*S,64*S),(0,0,0,0)); ImageDraw.Draw(im).ellipse((0,0,64*S-1,64*S-1), fill=W); im.resize((64,64),Image.LANCZOS).save(os.path.join(OUT,'circle.png'))
# soft vertical shade (white->transparent) for gradients
g = Image.new('RGBA',(4,128)); 
for y in range(128): 
    for x in range(4): g.putpixel((x,y),(255,255,255,int(255*(1-y/127))))
g.save(os.path.join(OUT,'fade.png'))

# XMB icon 144x80 and background 480x272
def logo(size):
    im = Image.new('RGBA',(size*S,size*S),(0,0,0,0)); d=ImageDraw.Draw(im); n=size*S
    d.rounded_rectangle((0,0,n-1,n-1), radius=n*0.24, fill=(30,215,96,255))
    for k,(h) in enumerate([0.30,0.55,0.38,0.62,0.30]):
        x=n*(0.24+k*0.13); bh=n*h; d.rounded_rectangle((x-n*0.04, n/2-bh/2, x+n*0.04, n/2+bh/2), radius=n*0.04, fill=(18,18,18,255))
    return im.resize((size,size),Image.LANCZOS)
from PIL import ImageFont
icon = Image.new('RGBA',(144,80),(18,18,18,255)); icon.alpha_composite(logo(52),(8,14))
f = ImageFont.truetype(os.path.join(OUT,'Figtree-Bold.ttf'), 22); ImageDraw.Draw(icon).text((66,26),'Musify',font=f,fill=(255,255,255,255))
icon.save(os.path.join(OUT,'ICON0.PNG'))
bg = Image.new('RGB',(480,272),(18,18,18)); d=ImageDraw.Draw(bg)
for y in range(272):
    t=y/271; d.line((0,y,480,y), fill=(int(30*(1-t)+18*t), int(110*(1-t)+18*t), int(60*(1-t)+18*t)))
bg.save(os.path.join(OUT,'PIC1.PNG'))
print('ok')
