#!/usr/bin/env python3
"""Render the original VUD09 identity and packageable indexed PNG8 resources.
Requires Pillow, DejaVu Sans. All third party marks identify their services.
Run from any directory; output goes beside source/.
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
import math

HERE = Path(__file__).resolve().parent
OUT = HERE.parent
S = 3
PALETTE = ['#49d39a', '#ef737d', '#78aaff', '#e38bc4']
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
BOLD = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'

def font(size, bold=False):
    return ImageFont.truetype(BOLD if bold else FONT, int(size*S))
def xy(p): return tuple(round(v*S) for v in p)
def polygon(d, pts, fill): d.polygon([xy(p) for p in pts],fill=fill)
def line(d, pts, fill, width):
    pts=[xy(p) for p in pts]; w=max(1,round(width*S))
    d.line(pts, fill=fill, width=w, joint='curve')
    for x,y in pts:
        r=w/2
        d.ellipse((int(x-r),int(y-r),int(x+r),int(y+r)), fill=fill)
def text(d,p,t,size,fill='#f3f7ff',bold=False,anchor='la'):
    d.text(xy(p),t,font=font(size,bold),fill=fill,anchor=anchor)
def rounded(d, box, r, fill, outline=None, width=1):
    d.rounded_rectangle(xy(box),radius=round(r*S),fill=fill,outline=outline,width=max(1,round(width*S)))
def gradient(w,h,cx,cy,spread,base=(8,13,23),glow=(28,67,118)):
    im=Image.new('RGB',(w,h))
    im.putdata([tuple(round(a+(b-a)*max(0,1-math.hypot(x-cx,y-cy)/spread)**.8) for a,b in zip(base,glow)) for y in range(h) for x in range(w)])
    return im.resize((w*S,h*S),Image.Resampling.BICUBIC)
def accents(d,cx,y,scale=1.0):
    for i,c in enumerate(PALETTE):
        x=cx-29*scale+i*16*scale
        rounded(d,(x,y,x+11*scale,y+3.5*scale),1.8*scale,c)
def logo(d,cx,cy,scale=1,word=True):
    # Original V/down-arrow mark, coordinate system centred at cx,cy.
    def p(x,y): return (cx+x*scale,cy+y*scale)
    line(d,[p(-32,-14),p(0,32),p(32,-14)],'#f6f9ff',8*scale)
    line(d,[p(0,-25),p(0,3)],'#43b9ff',5.5*scale)
    line(d,[p(-11,-8),p(0,3),p(11,-8)],'#43b9ff',5.5*scale)
    if word:
        text(d,p(0,43),'VUD09',16*scale,'#f7faff',True,'mt')
        accents(d,cx,cy+65*scale,scale)
def save(im, filename, wh):
    small=im.resize(wh, Image.Resampling.LANCZOS)
    # Indexed colour, exactly the format required by the Vita installer.
    rgb=small.convert('RGB')
    if filename=='bg0.png':
        # Reserve palette entries for the small, colourful marks; the large
        # dark-blue gradient would otherwise dominate adaptive quantization.
        global_palette=rgb.quantize(colors=140).getpalette()[:140*3]
        logo_palette=rgb.crop((35,254,450,325)).quantize(colors=104).getpalette()[:104*3]
        precise=[0x34,0xa8,0x53,0xfb,0xbc,0x04,0x42,0x85,0xf4,0xea,0x43,0x35,
                 0xe9,0xb0,0x22,0x43,0xb9,0xff,0xf6,0xf9,0xff,0x11,0x18,0x27,
                 0x49,0xd3,0x9a,0xef,0x73,0x7d,0x78,0xaa,0xff,0xe3,0x8b,0xc4]
        palette=Image.new('P',(1,1));palette.putpalette(global_palette+logo_palette+precise)
        pal=rgb.quantize(palette=palette,dither=Image.Dither.NONE)
    else:
        pal=rgb.quantize(colors=256,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE)
    pal.save(OUT/filename,optimize=True)
def brand_tile(im,d,x,y,n):
    side=56
    # Original provider identification graphics, same size and baseline.
    rounded(d,(x,y,x+side,y+side),10,'#182b44')
    if n=='drive':
        # 3-colour interlocking Drive mark with a small red corner.
        def pp(points): return [(x+a,y+b) for a,b in points]
        polygon(d,pp([(21,7),(34,7),(51,36),(38,36)]),'#fbbc04')
        polygon(d,pp([(21,7),(7,33),(14,45),(28,20)]),'#34a853')
        polygon(d,pp([(14,45),(8,34),(42,34),(49,45)]),'#4285f4')
        polygon(d,pp([(38,34),(51,34),(49,45)]),'#ea4335')
    else:
        mark=Image.open(HERE/(n+'.png')).convert('RGB')
        mark=mark.resize((side*S,side*S),Image.Resampling.LANCZOS)
        mask=Image.new('L',(side*S,side*S))
        ImageDraw.Draw(mask).rounded_rectangle((0,0,side*S-1,side*S-1),radius=10*S,fill=255)
        im.paste(mark,xy((x,y)),mask)
    label={'drive':'Drive','mediafire':'MediaFire','gofile':'Gofile','github':'GitHub','archive':'Archive'}[n]
    text(d,(x+side/2,y+67),label,13,'#c6d8ee',False,'mt')

# Bubble is naturally cropped circularly by the OS; keep all content inside safe area.
im=gradient(128,128,85,55,110,(13,19,30),(22,45,74)); d=ImageDraw.Draw(im)
d.ellipse(xy((3,3,125,125)),fill='#111827',outline='#4b5b73',width=2*S)
logo(d,64,53,.86)
save(im,'icon0.png',(128,128))

# The ad0 frame1 contains the separately clickable Iniciar asset.
# The logo on the right is part of the background.
im=gradient(840,500,680,270,680); d=ImageDraw.Draw(im)
for r in [75,120,165,210,255]:
    d.ellipse(xy((665-r,248-r,665+r,248+r)),outline='#27466a',width=S)
text(d,(38,42),'VITA UNIVERSAL DOWNLOADER',23,bold=True)
text(d,(40,103),'Descarga archivos y carpetas.',20,'#c5d4e7')
text(d,(40,135),'Explora servidores y repositorios.',20,'#c5d4e7')
text(d,(40,167),'Extrae archivos comprimidos.',20,'#c5d4e7')
text(d,(40,207),'Sin plugins de internet adicionales.',17,'#69c5ff')
for i,n in enumerate(['drive','mediafire','gofile','github','archive']):
    brand_tile(im,d,40+86*i,260,n)
logo(d,650,278,1.75)
text(d,(40,449),'Developed by PsDroid09',16,'#8e9eb7')
text(d,(800,449),'1.0',16,'#8e9eb7',False,'ra')
save(im,'bg0.png',(840,500))

# Clickable frame1 image, separate from bg0; template.xml targets psla:eboot.
# Transparent corners stay clean on the background.
im=Image.new('RGBA',(262*S,58*S),(0,0,0,0));d=ImageDraw.Draw(im)
rounded(d,(0,0,262,58),9,'#e8efff')
text(d,(131,29),'Iniciar',22,'#14213b',True,'mm')
# Keep a proper PNG8 alpha palette for the console.
small=im.resize((262,58),Image.Resampling.LANCZOS)
small.quantize(colors=256,method=Image.Quantize.FASTOCTREE,dither=Image.Dither.NONE).save(OUT/'frame1.png',optimize=True)

# Original branded splash while the executable loads.
im=gradient(960,544,480,242,610); d=ImageDraw.Draw(im)
for r in [100,160,220,280]:
    d.ellipse(xy((480-r,257-r,480+r,257+r)),outline='#244465',width=S)
logo(d,480,214,2.45)
text(d,(480,490),'PsDroid09',18,'#8e9eb7',False,'mt')
save(im,'pic0.png',(960,544))
