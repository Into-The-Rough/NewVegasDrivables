"""Draw the hoverbike's emissive glass displays at their measured proportions."""
import math
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

INK = (167, 240, 238)
CYAN = (43, 180, 185)
DIM = (19, 66, 76)
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
MONO = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'


def save_dds(image, path):
    image = image.convert('RGBA')
    levels = [image]
    while levels[-1].size != (1, 1):
        w, h = levels[-1].size
        levels.append(levels[-1].resize((max(1, w//2), max(1, h//2)), Image.Resampling.LANCZOS))
    import io
    encoded = []
    header = None
    for level in levels:
        stream = io.BytesIO()
        w,h = level.size
        level.resize((max(4,w),max(4,h)),Image.Resampling.NEAREST).save(stream,format='DDS',pixel_format='DXT5')
        if header is None: header = bytearray(stream.getvalue()[:128])
        encoded.append(stream.getvalue()[128:])
    flags = struct.unpack_from('<I', header, 8)[0]
    struct.pack_into('<I', header, 8, flags | 0x20000)
    struct.pack_into('<I', header, 12, image.height)
    struct.pack_into('<I', header, 16, image.width)
    struct.pack_into('<I', header, 20, len(encoded[0]))
    struct.pack_into('<I', header, 28, len(levels))
    struct.pack_into('<I', header, 108, 0x401008)
    with Path(path).open('wb') as out:
        out.write(header)
        for payload in encoded: out.write(payload)


def panel(name, bounds, radius=None):
    low, high = np.round(np.asarray(bounds), 5)
    width, height = high-low
    size = (2048, 1024) if width > height else (1024, 2048)
    if name == 'Speed': size = (2048, 2048)
    scale = 2
    canvas = Image.new('RGB', (size[0]*scale, size[1]*scale), (4, 12, 18))
    d = ImageDraw.Draw(canvas)
    px = size[0]*scale/width
    py = size[1]*scale/height

    def point(x, y): return ((x-low[0])*px, (high[1]-y)*py)
    def line(points, colour=CYAN, thickness=.025):
        d.line([point(*p) for p in points], fill=colour, width=max(1, round(thickness*min(px,py))), joint='curve')
    def arc(r, first, last, colour=CYAN, thickness=.035, origin=(0,0)):
        points = [(origin[0]+r*math.sin(math.radians(a)), origin[1]+r*math.cos(math.radians(a)))
                  for a in np.linspace(first, last, max(3, int(abs(last-first)*2)))]
        line(points, colour, thickness)
    def text(position, value, height=.42, colour=INK, anchor='mm', mono=False):
        font = ImageFont.truetype(MONO if mono else FONT, round(height*py))
        #render text in model proportions, so narrow portrait panels do not stretch glyphs
        box = font.getbbox(value)
        glyph = Image.new('RGBA', (box[2]-box[0]+8,box[3]-box[1]+8))
        ImageDraw.Draw(glyph).text((4-box[0],4-box[1]),value,font=font,fill=colour+(255,))
        glyph = glyph.resize((max(1,round(glyph.width*px/py)),glyph.height),Image.Resampling.LANCZOS)
        x,y=point(*position)
        if anchor == 'mm': x-=glyph.width/2
        y-=glyph.height/2
        canvas.paste(glyph,(round(x),round(y)),glyph)

    margin = .24
    x0,y0 = low+margin
    x1,y1 = high-margin
    bevel = .46
    frame=[(x0+bevel,y0),(x1-bevel,y0),(x1,y0+bevel),(x1,y1-bevel),
           (x1-bevel,y1),(x0+bevel,y1),(x0,y1-bevel),(x0,y0+bevel),(x0+bevel,y0)]
    line(frame,DIM,.04)
    for x, sign in [(x0,1),(x1,-1)]:
        for y, sy in [(y0,1),(y1,-1)]:
            line([(x+sign*.15,y+sy*1.4),(x+sign*.15,y+sy*.6),
                  (x+sign*.6,y+sy*.15),(x+sign*1.4,y+sy*.15)],CYAN,.04)

    def glyph(x,y,index,colour=CYAN):
        h=.19
        paths=[[(0,-2),(1,-1),(1,1),(0,2),(-1,1),(-1,-1),(0,-2)],
               [(-1,-2),(1,-1),(0,0),(1,1),(-1,2)],
               [(0,-2),(0,2),(-1,1),(1,-1)],
               [(-1,-2),(1,0),(-1,2),(-1,0),(1,0)]]
        line([(x+a*h,y+b*h) for a,b in paths[index%4]],colour,.035)

    if radius:
        for start in (-142,-47,48,143): arc(radius*1.035,start,start+76,DIM,.018)
        for i in range(51):
            a=-135+i*5.4
            arc(radius*.96,a-1.9,a+1.9,INK if i%10==0 else CYAN,.11 if i%10==0 else .065)
        arc(radius*.84,-135,135,DIM,.025)
        for i in range(6):
            a=math.radians(-135+i*54)
            text((radius*.70*math.sin(a),radius*.70*math.cos(a)),str(i*20),radius*.092)
        for first,last in ((-120,-28),(0,77),(105,153),(174,236)):
            arc(radius*.43,first,last,DIM,.024)
        arc(radius*.34,-36,91,CYAN,.034)
        arc(radius*.27,134,273,CYAN,.022)
        glyph(0,0,3,INK)
        glyph(-radius*.17,0,2,DIM)
        glyph(radius*.17,0,1,DIM)
        label = 'VELOCITY' if name == 'Speed' else 'INTEGRITY'
        text((0,-radius*.38),label,radius*.072,CYAN)
        text((0,-radius*.54),'MPH' if name == 'Speed' else '%',radius*.08,INK,mono=True)
        text((0,-radius*.87),'GROUND VECTOR' if name == 'Speed' else 'HULL',radius*.053,CYAN)
        if name == 'Speed':
            for side in (-1,1):
                x=side*(radius+2.0)
                line([(x,3.7),(x,2.7),(x-side*.6,2.1),(x-side*.6,-2.1),(x,-2.7),(x,-3.7)],DIM,.035)
                for j in range(5): glyph(x+side*.5,1.65-j*.82,j+int(side),CYAN if j==2 else DIM)
                for j in range(7):
                    z=-4.8+j*.13
                    line([(x-.45,z),(x+.45-(j%3)*.16,z)],DIM,.025)
        else:
            for j in range(3):glyph((j-1)*.68,y1-.88,j+1)
            for j in range(3):glyph((j-1)*.68,y0+1.2,j+2,DIM)
    elif name == 'AuxRight':
        #decorative field diagram, deliberately unnumbered
        for r in (1.25,1.7,2.65,3.25):
            for a in (-130,0,130):arc(r,a,a+91,DIM if r in (1.7,3.25) else CYAN,.03)
        for i in range(3):glyph((i-1)*.65,0,i,INK)
        for j in range(4):glyph((j-1.5)*.85,y1-1,j,DIM)
        line([(-2.8,y0+1.2),(-1.5,y0+1.2),(-.8,y0+1.8),(.8,y0+1.8),(1.5,y0+1.2),(2.8,y0+1.2)],CYAN,.025)
    else:
        for j in range(7):glyph((j-3)*.83,0,j,CYAN if j in (1,4) else DIM)
        line([(-2.9,.85),(-1.8,.85),(-1.35,1.15),(1.35,1.15),(1.8,.85),(2.9,.85)],DIM,.03)

    glow=canvas.filter(ImageFilter.GaussianBlur(min(px,py)*.035))
    canvas=Image.blend(canvas,Image.fromarray(np.minimum(np.asarray(canvas,dtype=np.uint16)+np.asarray(glow,dtype=np.uint16)//4,255).astype('uint8')), .5)
    return canvas.resize(size,Image.Resampling.LANCZOS)
