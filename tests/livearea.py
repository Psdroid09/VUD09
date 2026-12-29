#!/usr/bin/env python3
"""Validate sources and the final VPK's branding, version and launcher."""
import argparse
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
from zipfile import ZipFile
import zlib

root = Path(__file__).resolve().parents[1]
live = root / 'experimental/scepaf/livearea'
assets = {
    'icon0.png': ('sce_sys/icon0.png', (128,128)),
    'pic0.png': ('sce_sys/pic0.png', (960,544)),
    'bg0.png': ('sce_sys/livearea/contents/bg0.png', (840,500)),
    'frame1.png': ('sce_sys/livearea/contents/frame1.png', (262,58)),
}
def png(data, dims):
    assert data[:8] == b'\x89PNG\r\n\x1a\n'
    w,h,depth,ctype,compress,filtering,interlace = struct.unpack('>IIBBBBB',data[16:29])
    assert (w,h)==dims and depth==8 and ctype==3, ((w,h),depth,ctype)
    assert compress==filtering==interlace==0
    i=8
    chunks=[]
    while i<len(data):
        size=struct.unpack_from('>I',data,i)[0]
        typ=data[i+4:i+8]; body=data[i+8:i+8+size]
        crc=struct.unpack_from('>I',data,i+8+size)[0]
        assert zlib.crc32(typ+body)&0xffffffff==crc
        chunks.append(typ)
        i+=size+12
    assert i==len(data) and b'PLTE' in chunks and chunks[-1]==b'IEND'
def template(data):
    doc=ET.fromstring(data)
    assert doc.tag=='livearea' and doc.attrib['style']=='ad0'
    assert doc.findtext('livearea-background/image')=='bg0.png'
    item=doc.find("frame[@id='frame1']/liveitem")
    assert item is not None and item.findtext('target')=='psla:eboot'
    assert item.findtext('image')=='frame1.png'
    assert (item.find('image').get('width'),item.find('image').get('height'))==('262','58')
    assert doc.find('gate') is None
def sfo(data):
    magic,version,keys,values,n=struct.unpack_from('<4sIIII',data)
    assert magic==b'\x00PSF'
    fields={}
    for i in range(n):
        key,fmt,length,maxlen,offset=struct.unpack_from('<HHIII',data,20+i*16)
        end=data.index(b'\0',keys+key)
        label=data[keys+key:end].decode('ascii')
        fields[label]=data[values+offset:values+offset+length].rstrip(b'\0')
    assert fields['TITLE_ID']==b'PSDNP0001', fields
    assert fields['APP_VER']==b'01.00', fields
    assert fields['TITLE']==b'VUD09', fields

parser=argparse.ArgumentParser()
parser.add_argument('--vpk',type=Path)
args=parser.parse_args()
for src,(dest,dims) in assets.items():
    png((live/src).read_bytes(),dims)
template((live/'template.xml').read_bytes())
if args.vpk:
    with ZipFile(args.vpk) as z:
        assert z.testzip() is None
        for src,(dest,dims) in assets.items():
            data=z.read(dest)
            png(data,dims)
            assert data==(live/src).read_bytes(),dest
        template(z.read('sce_sys/livearea/contents/template.xml'))
        sfo(z.read('sce_sys/param.sfo'))
        assert z.getinfo('eboot.bin').file_size>0
        assert z.getinfo('resource/vud_native.rco').file_size>0
print('VUD09 version, assets and LiveArea checks passed' if args.vpk else 'VUD09 LiveArea source assets passed')
