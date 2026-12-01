"""Draw worn pod dial faces for the light bikes: scratched, grimy and sun faded."""
import math
import random
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

from hoverbike_display_art import save_dds

FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf'
SIZE = 512
LABELS = dict(Speed=('MPH', [(i*5, str(i*20)) for i in range(7)]),
              Fuel=('FUEL', [(0, 'E'), (15, '1/2'), (30, 'F')]),
              Condition=('COND', [(0, '0'), (15, '50'), (30, '100')]))


def grime(image, seed, strength=1.0):
    rng = random.Random(seed)
    w, h = image.size
    layer = Image.new('RGBA', image.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    #dust blotches, darker and denser at the rim
    for _ in range(int(140*strength)):
        a = rng.uniform(0, math.tau)
        r = rng.uniform(.45, 1.0)*w/2
        x, y = w/2+r*math.cos(a), h/2+r*math.sin(a)
        s = rng.uniform(4, 26)
        d.ellipse((x-s, y-s*.7, x+s, y+s*.7), fill=(28, 24, 16, int(rng.uniform(18, 60)*strength)))
    for _ in range(int(60*strength)):
        x, y = rng.uniform(0, w), rng.uniform(0, h)
        s = rng.uniform(2, 9)
        d.ellipse((x-s, y-s, x+s, y+s), fill=(70, 60, 40, int(rng.uniform(10, 35)*strength)))
    layer = layer.filter(ImageFilter.GaussianBlur(5))
    image.alpha_composite(layer)
    #fine scratches across the glass
    layer = Image.new('RGBA', image.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    for _ in range(int(70*strength)):
        x, y = rng.uniform(0, w), rng.uniform(0, h)
        a = rng.uniform(-.6, .6)+rng.choice((0, 1.3))
        length = rng.uniform(20, 160)
        d.line((x, y, x+length*math.cos(a), y+length*math.sin(a)),
               fill=(230, 225, 210, int(rng.uniform(10, 42)*strength)), width=1)
    for _ in range(int(8*strength)):
        x, y = rng.uniform(0, w), rng.uniform(0, h)
        a = rng.uniform(-.8, .8)
        length = rng.uniform(120, 360)
        d.line((x, y, x+length*math.cos(a), y+length*math.sin(a)),
               fill=(240, 235, 220, int(rng.uniform(25, 55)*strength)), width=2)
    image.alpha_composite(layer.filter(ImageFilter.GaussianBlur(.6)))
    #speckle, then a soft glare band on the glass and a rim vignette
    noise = np.array(image).astype(np.int16)
    speck = np.random.RandomState(seed).normal(0, 7*strength, noise.shape[:2])
    noise[:, :, :3] = np.clip(noise[:, :, :3]+speck[:, :, None], 0, 255)
    image = Image.fromarray(noise.astype(np.uint8), 'RGBA')
    glare = Image.new('RGBA', image.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(glare)
    d.polygon([(w*.05, h*.55), (w*.55, h*.05), (w*.75, h*.12), (w*.18, h*.72)], fill=(255, 250, 235, int(22*strength)))
    image.alpha_composite(glare.filter(ImageFilter.GaussianBlur(28)))
    yy, xx = np.mgrid[0:h, 0:w]
    rad = np.sqrt((xx-w/2)**2+(yy-h/2)**2)/(w/2)
    shade = np.clip(1-np.clip(rad-.78, 0, 1)*1.6, .45, 1)
    arr = np.array(image).astype(np.float32)
    arr[:, :, :3] *= shade[:, :, None]
    return Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), 'RGBA')


def face(name, seed):
    label, marks = LABELS[name]
    im = Image.new('RGBA', (SIZE, SIZE), (46, 48, 42, 255))
    d = ImageDraw.Draw(im)
    #faded cream ink on a dark olive dial, a little uneven
    ink = (206, 194, 160, 255)
    c = SIZE/2
    for tick in range(31):
        a = math.radians(-135+tick*9)
        def pt(r): return (c+r*math.sin(a), c-r*math.cos(a))
        major = tick % 5 == 0
        d.line((pt(222), pt(192 if major else 208)), fill=ink, width=7 if major else 4)
    font = ImageFont.truetype(FONT, 44 if name == 'Speed' else 40)
    small = ImageFont.truetype(FONT, 30)
    for tick, text in marks:
        a = math.radians(-135+tick*9)
        d.text((c+146*math.sin(a), c-146*math.cos(a)), text, font=font, anchor='mm', fill=ink)
    d.text((c, c+104), label, font=small, anchor='mm', fill=ink)
    d.ellipse((c-14, c-14, c+14, c+14), fill=(28, 26, 22, 255))
    #printed scale slightly faded towards the sun side
    arr = np.array(im).astype(np.float32)
    yy, xx = np.mgrid[0:SIZE, 0:SIZE]
    fade = 1-.12*np.clip((xx-yy)/SIZE+.5, 0, 1)
    arr[:, :, :3] *= fade[:, :, None]
    im = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), 'RGBA')
    return grime(im, seed)


def housing(seed):
    rng = np.random.RandomState(seed)
    base = np.zeros((128, 128, 3), np.float32)+np.array([58, 56, 50], np.float32)
    base += rng.normal(0, 9, (128, 128, 1))
    im = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), 'RGB').convert('RGBA')
    d = ImageDraw.Draw(im)
    r = random.Random(seed)
    for _ in range(14):
        x, y = r.uniform(0, 128), r.uniform(0, 128)
        s = r.uniform(1.5, 4)
        d.ellipse((x-s, y-s*.6, x+s, y+s*.6), fill=(74, 48, 30, r.randint(30, 70)))
    for _ in range(30):
        x, y = r.uniform(0, 128), r.uniform(0, 128)
        d.line((x, y, x+r.uniform(-30, 30), y+r.uniform(-8, 8)), fill=(96, 92, 84, r.randint(20, 50)), width=1)
    for _ in range(6):
        x, y = r.uniform(0, 128), r.uniform(0, 128)
        d.line((x, y, x+r.uniform(-40, 40), y+r.uniform(-40, 40)), fill=(132, 128, 116, r.randint(25, 45)), width=1)
    return im.filter(ImageFilter.GaussianBlur(.5))


def build(output):
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    for i, name in enumerate(LABELS):
        save_dds(face(name, 11+i), output/f'{name.lower()}_worn.dds')
    save_dds(housing(7), output/'housing_worn.dds')
    save_dds(Image.new('RGBA', (8, 8), (196, 96, 48, 255)), output/'needle.dds')
    Image.new('RGBA', (4, 4), (128, 128, 255, 0)).save(output/'flat_n.dds')


if __name__ == '__main__':
    build(Path(__file__).resolve().parents[1]/'mod/textures/drivables/light_bike_instruments')
