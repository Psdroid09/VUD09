"""Generate original, compact blue UI textures with no external libraries."""
import math, struct, zlib, pathlib, sys
out=pathlib.Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
def png(name,w,h,fn):
    def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
    raw=b''.join(b'\0'+bytes(v for x in range(w) for v in fn(x,y,w,h)) for y in range(h))
    (out/(name+'.png')).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))
def clamp(v):return max(0,min(255,int(v)))
def background(x,y,w,h):
    u=x/w;v=y/h
    wave=math.exp(-((v-(.78-.24*math.sin(u*3.8)))/.075)**2)
    ribbon=math.exp(-((v-(.31-.26*math.sin(u*2.7)))/.043)**2)
    light=math.exp(-((u-.12)**2+(v-.76)**2)/.16)
    return tuple(map(clamp,(4+6*wave,18+29*light+22*wave+12*ribbon,58+55*light+66*wave+45*ribbon,255)))
def rounded(top,bottom,edge,r):
    def draw(x,y,w,h):
        dx=max(r-x-.5,0,x+.5-(w-r));dy=max(r-y-.5,0,y+.5-(h-r));dist=math.hypot(dx,dy)-r
        alpha=max(0,min(1,.5-dist));t=y/max(1,h-1)
        col=edge if dist> -1.4 else tuple(a+(b-a)*t for a,b in zip(top,bottom))
        return tuple(map(clamp,(*col,255*alpha)))
    return draw
# Low-contrast charcoal background; blue brand and active controls.
def dark(x,y,w,h):
    t=y/(h-1)
    return (12+int(4*t),17+int(5*t),26+int(8*t),255)
def brand(x,y,w,h):
    t=y/(h-1)
    return (int(10+5*t),int(63+47*(1-t)),int(140+78*(1-t)),255)
# Original backgrounds: textured gradients, soft ribbons, no copied console assets.
def mix(a,b,t): return tuple(a[i]+(b[i]-a[i])*t for i in range(3))
legacy=[(230,0,18),(243,195,0),(0,172,159),(0,114,206)]
def legacy_color(u):
    x=min(2.9999,max(0,u*3));i=int(x)
    return mix(legacy[i],legacy[i+1],x-i)
def theme(kind,x,y,w,h):
    u=x/(w-1);v=y/(h-1)
    if kind==0:
        center=math.exp(-((u-.47)**2+(v-.42)**2)/.18)
        base=mix((2,9,25),(6,50,105),center)
        centerline=.70-.30*math.sin(u*3.4)
        shine=sum(math.exp(-((v-centerline-j*.018)/.0075)**2)*.15 for j in range(-4,5))
        col=mix(base,(106,190,255),min(.38,shine))
    elif kind==1:
        base=mix((7,10,25),(15,33,71),.35+.32*math.sin(v*2.0+u))
        centerline=.74-.46*u+.10*math.sin(u*6.0)
        light=sum(math.exp(-((v-centerline-j*.021)/.008)**2)*.32 for j in range(-4,5))
        glow=.18*math.exp(-((v-centerline)/.14)**2)
        col=mix(base,legacy_color(u),min(.65,light+glow))
    elif kind==2:
        base=mix((3,5,10),(7,19,37),v)
        centerline=.98-.76*u**1.7
        ribbon=math.exp(-((v-centerline)/.095)**2)
        line=math.exp(-((v-centerline-.07)/.006)**2)
        col=mix(base,(25,105,228),.35*ribbon+.13*line)
    else:
        base=mix((9,16,43),(16,46,83),math.exp(-((u-.55)**2+(v-.40)**2)/.25))
        centerline=.84-.25*u+.10*math.sin(5.5*u)
        line=math.exp(-((v-centerline)/.009)**2)
        halo=math.exp(-((v-centerline)/.04)**2)
        col=mix(base,legacy_color(u),.44*line+.10*halo)
    return tuple(map(clamp,(*col,255)))
for i,name in enumerate(('blue_horizon','legacy_aurora','oled_sapphire','signature_legacy')):
    png(name,480,272,lambda x,y,w,h,i=i:theme(i,x,y,w,h))
# Unique RGBA frame for the QR view (the scanner updates a separate texture).
png('qr_preview',480,360,lambda x,y,w,h:(8,15,25,255 if x or y else 254))
png('waves',480,272,background)
png('sidebar',85,272,lambda x,y,w,h:(12,23,38,255))
png('brand',170,152,brand)
png('button',112,46,rounded((38,49,66),(27,36,50),(56,70,90),7))
png('selected',150,44,rounded((10,132,227),(0,88,192),(29,149,235),8))
png('card',376,110,rounded((29,39,54),(23,31,44),(51,65,83),9))
png('row',376,49,rounded((27,37,51),(23,31,43),(47,60,77),7))
png('input',194,46,rounded((25,34,48),(23,31,44),(65,80,101),8))
png('transparent',4,4,lambda x,y,w,h:(0,0,0,0))
png('sleep_black',4,4,lambda x,y,w,h:(0,0,0,255))
# Original line icons, supersampled for clean small-size rendering.
def icon(name,segments=(),circles=(),color=(224,235,249),w=48,h=48,thickness=2):
    def pix(x,y,W,H):
        def dist(px,py):
            d=99
            for a,b,c,e in segments:
                vx=c-a;vy=e-b;t=max(0,min(1,((px-a)*vx+(py-b)*vy)/max(.001,vx*vx+vy*vy)))
                d=min(d,math.hypot(px-a-t*vx,py-b-t*vy))
            for a,b,r in circles:d=min(d,abs(math.hypot(px-a,py-b)-r))
            return d
        return (*color,clamp(255*(thickness+.5-dist(x+.5,y+.5))))
    png(name,w,h,pix)
def poly(points):return [(*a,*b) for a,b in zip(points,points[1:])]
# Shared classic controller palette for the four visible sidebar tabs.
PS_GREEN=(65,210,163)
PS_RED=(255,92,103)
PS_BLUE=(89,161,255)
PS_PINK=(235,130,223)
icon('downloads',[(24,6,24,31),(13,20,24,31),(24,31,35,20),(8,33,8,42),(8,42,40,42),(40,42,40,33)],color=PS_GREEN)
icon('queue',[(17,y,42,y) for y in (12,24,36)]+[(7,y,9,y) for y in (12,24,36)],color=PS_RED)
folder=poly([(6,11),(19,11),(23,17),(42,17),(42,40),(6,40),(6,11)])
icon('files',folder)
icon('folder',folder,color=(243,195,0))
star=[(24+ (19 if i%2==0 else 8)*math.sin(i*math.pi/5),24-(19 if i%2==0 else 8)*math.cos(i*math.pi/5)) for i in range(11)]
icon('favorites',poly(star),color=PS_BLUE)
icon('settings',[(24+17*math.sin(i*math.pi/4),24+17*math.cos(i*math.pi/4),24+22*math.sin(i*math.pi/4),24+22*math.cos(i*math.pi/4)) for i in range(8)],[(24,24,16),(24,24,6)],color=PS_PINK)
icon('brand_icon',[(7,9,24,37),(24,37,41,9),(24,9,24,24)],color=(255,255,255),thickness=3)
icon('file',poly([(8,4),(30,4),(41,15),(41,44),(8,44),(8,4)])+[(30,4,30,15),(30,15,41,15),(24,8,24,30)],color=(243,195,0))
icon('pad',poly([(12,6),(3,24),(21,24),(12,6)])+[(60,7,77,24),(77,7,60,24)]+poly([(89,7),(106,7),(106,24),(89,24),(89,7)]),[(41,15,9)],color=(134,153,180),w=110,h=30,thickness=1.4)

# Classic PlayStation-style controller symbols, original vector geometry.
# Alpha coverage is computed analytically and downsampled by the UI.
icon('ps_cross',[(15,15,33,33),(33,15,15,33)],[(24,24,21)],color=PS_BLUE,thickness=1.9)
icon('ps_circle',[],[(24,24,12),(24,24,21)],color=PS_RED,thickness=1.9)
icon('ps_square',poly([(14,14),(34,14),(34,34),(14,34),(14,14)]),[(24,24,21)],color=PS_PINK,thickness=1.9)
icon('ps_triangle',poly([(24,11),(36,34),(12,34),(24,11)]),[(24,24,21)],color=PS_GREEN,thickness=1.9)
icon('ps_vertical',[(24,6,24,42),(15,15,24,6),(24,6,33,15),(15,33,24,42),(24,42,33,33)],thickness=2)
icon('ps_horizontal',[(6,24,42,24),(15,15,6,24),(6,24,15,33),(33,15,42,24),(42,24,33,33)],thickness=2)

# Draw in continuous 48-unit coordinates, integrating 16 samples per pixel.
def service(name, rgb, lines, rings=()):
    def pixel(x,y,w,h):
        def sample(a,b):
            for u,v,r in rings:
                if abs(math.hypot(a-u,b-v)-r)<1.7:return True
            for u,v,i,j in lines:
                dx=i-u;dy=j-v
                t=max(0,min(1,((a-u)*dx+(b-v)*dy)/max(0.01,dx*dx+dy*dy)))
                if (a-u-t*dx)**2+(b-v-t*dy)**2<3.1:return True
            return False
        coverage=sum(sample((x+(i+.5)/4)*48/w,(y+(j+.5)/4)*48/h) for i in range(4) for j in range(4))
        return (*rgb,round(255*coverage/16))
    png('srv_'+name,40,40,pixel)
# Drive's three interlocking bands, with an open center and seams.
# All server glyphs retain their recognizable shapes and share the sidebar palette.
def drive_mark(x,y,w,h):
    polys=[[(15,4),(24,4),(10,29),(2,29)],[(26,4),(32,4),(46,29),(35,29)],
           [(3,31),(45,31),(38,43),(10,43)]]
    def inside(a,b,p):
        c=[(p[(i+1)%len(p)][0]-u)*(b-v)-(p[(i+1)%len(p)][1]-v)*(a-u) for i,(u,v) in enumerate(p)]
        return all(z>=0 for z in c) or all(z<=0 for z in c)
    coverage=sum(any(inside((x+(i+.5)/4)*48/w,(y+(j+.5)/4)*48/h,p) for p in polys)
                 for i in range(4) for j in range(4))
    return (*PS_GREEN,round(255*coverage/16))
png('srv_drive',40,40,drive_mark)
service('media',PS_RED,[(3,16,18,16),(7,23,15,23),(3,30,17,30)],[(29,24,14),(29,24,6)])
service('github',PS_BLUE,[(13,14,13,33),(13,26,34,18),(34,18,34,14)],[(13,9,5),(13,38,5),(34,9,5)])
service('archive',PS_PINK,poly([(4,16),(24,6),(44,16),(4,16)])+[(x,21,x,34) for x in range(9,40,10)]+[(5,40,43,40)])
service('gofile',PS_GREEN,poly([(5,12),(18,12),(23,17),(43,17),(43,38),(5,38),(5,12)])+[(6,23,43,23)])
service('http',PS_RED,[(6,24,42,24)]+poly([(24,6),(16,18),(16,30),(24,42),(32,30),(32,18),(24,6)]),[(24,24,18)])

icon('profile',[(8,41,8,35),(8,35,15,29),(15,29,33,29),(33,29,40,35),(40,35,40,41)],[(24,15,9)],color=(161,208,255))

# URL actions: the original app logo is untouched.
icon('url_plus',[(24,10,24,38),(10,24,38,24)],color=(255,255,255),thickness=2.4)
# Two open links with a diagonal connector. Keep the existing texture ID.
def link_half(sign):
    points=[(3,8),(14,8)]
    points.extend((14+8*math.sin(i*math.pi/16),8*math.cos(i*math.pi/16)) for i in range(1,17))
    points.append((3,-8))
    return poly([(24+sign*(u+v)/math.sqrt(2),24+sign*(v-u)/math.sqrt(2)) for u,v in points])
icon('url_qr',link_half(1)+link_half(-1)+[(17,31,31,17)],color=(245,249,255),thickness=2.35)

icon('action_play',poly([(15,10),(38,24),(15,38),(15,10)]),color=(75,169,255),thickness=2.1)
icon('action_pause',[(18,12,18,36),(30,12,30,36)],color=(243,195,0),thickness=2.5)

# Private mutable surfaces: unique PNGs prevent texture deduplication.
for i in range(5):
    png('avatar'+str(i),64,64,lambda x,y,w,h,i=i:(10,20,35,250-i if x==0 and y==0 else 255))
png('wifi_qr',132,132,lambda x,y,w,h:(254 if x==0 and y==0 else 255,255,255,255))
