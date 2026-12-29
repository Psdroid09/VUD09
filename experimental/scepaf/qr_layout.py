# Expand the QR view at build time. At most 13 black runs per 25-module row.
from pathlib import Path
import sys
source,out,headers=map(Path,sys.argv[1:])
xml=source.read_text(encoding="utf8")
style='<style_plane color="{0}, {0}, {0}, 1" planeobj="{1}_obj" id="{1}"><planeobj id="{1}_obj"/></style_plane>'
names=['qr_run_%d'%i for i in range(325)]
planes='<plane id="qr_back" style="qr_white"><layout_hint size="264, 264" pos="87, -22"/></plane>'
planes+=''.join('<plane id="%s" style="qr_black"><layout_hint size="8, 8" pos="87, -22"/></plane>'%n for n in names)
out.write_text(xml.replace('</page>',planes+'</page>').replace('</styletable>',style.format(1,'qr_white')+style.format(0,'qr_black')+'</styletable>'),encoding="utf8")
headers.write_text("static const unsigned qr_runs[]={"+','.join(names)+"};\n")
