"""Paint the H1's default, Nuka-Cola and Sunset Sarsaparilla body textures.

Every paint texel is baked to its point and face normal on the truck, so the designs
are drawn in flat side, top and rear views and projected onto the panels they face.
Texels shared by several faces keep the plain body colour. The source paint's wear
multiplies whatever colour a panel takes, and the source paint mask limits the
repaint to bodywork."""
import argparse
import hashlib
import json
import math
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/hummer-h1-monster-truck'
SOURCE = WORK / 'source/textures'
LOGOS = ROOT / 'assets/source/hummer-liveries'
PNG = WORK / 'textures_png'
DDS = ROOT / 'mod/textures/drivables'
REPORT = WORK / 'liveries.json'
FONTS = Path('/mnt/c/Windows/Fonts')
TEXCONV = Path('/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe')
N = 2048
#canvas pixels per game unit
K = 6
#letters inside tight boxes, filled from the surrounding paint
STENCILS = [(688, 203, 830, 239), (683, 1738, 830, 1771), (196, 726, 351, 764), (193, 1151, 351, 1189),
            (1936, 858, 1970, 1060)]
#the fuel filler warning runs under the sponsor rear quarter badges
FILLER_WARNING = [(1422, 205, 1608, 240)]
#the painted cargo straps across the doors, each arm as a line in texels
STRAPS = [((970, 155), (1090, 385)), ((1200, 165), (1090, 385)), ((1115, 1585), (1010, 1855)),
          ((1115, 1585), (1230, 1855))]
#canvas frames in game units: horizontal reads left to right for a viewer facing that face, vertical up
FRAMES = {
    'left': (lambda p: -p[..., 0], lambda p: p[..., 2], (-240, 210), (70, 270)),
    'right': (lambda p: p[..., 0], lambda p: p[..., 2], (-210, 240), (70, 270)),
    'top': (lambda p: p[..., 1], lambda p: -p[..., 0], (-90, 90), (-240, 210)),
    'rear': (lambda p: -p[..., 1], lambda p: p[..., 2], (-90, 90), (70, 270)),
    'front': (lambda p: p[..., 1], lambda p: p[..., 2], (-90, 90), (70, 270)),
}


def bake():
    pos = np.zeros((N, N, 3), np.float32)
    nrm = np.zeros((N, N, 3), np.float32)
    hits = np.zeros((N, N), np.uint8)
    for shape in json.loads((WORK / 'geometry.json').read_text()):
        if shape['material'] != 'paint':
            continue
        vertices = np.array(shape['vertices'], float)
        uvs = np.array(shape['uvs'], float)
        for tri in shape['triangles']:
            a, b, c = vertices[tri]
            normal = np.cross(b - a, c - a)
            length = np.linalg.norm(normal)
            if length < 1e-9:
                continue
            uv = uvs[tri] * N
            x0, y0 = np.maximum(np.floor(uv.min(0)).astype(int), 0)
            x1, y1 = np.minimum(np.ceil(uv.max(0)).astype(int), N - 1)
            if x1 < x0 or y1 < y0:
                continue
            xs, ys = np.meshgrid(np.arange(x0, x1 + 1) + .5, np.arange(y0, y1 + 1) + .5)
            d = (uv[1, 1] - uv[2, 1]) * (uv[0, 0] - uv[2, 0]) + (uv[2, 0] - uv[1, 0]) * (uv[0, 1] - uv[2, 1])
            if abs(d) < 1e-12:
                continue
            w0 = ((uv[1, 1] - uv[2, 1]) * (xs - uv[2, 0]) + (uv[2, 0] - uv[1, 0]) * (ys - uv[2, 1])) / d
            w1 = ((uv[2, 1] - uv[0, 1]) * (xs - uv[2, 0]) + (uv[0, 0] - uv[2, 0]) * (ys - uv[2, 1])) / d
            w2 = 1 - w0 - w1
            inside = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
            if not inside.any():
                continue
            point = w0[..., None] * a + w1[..., None] * b + w2[..., None] * c
            yy, xx = np.nonzero(inside)
            yy += y0
            xx += x0
            pos[yy, xx] = point[inside]
            nrm[yy, xx] = normal / length
            hits[yy, xx] = np.minimum(hits[yy, xx] + 1, 255)
    return pos, nrm, hits


def logo(name):
    image = np.asarray(Image.open(LOGOS / name).convert('RGBA')).astype(np.float32)
    dark = image[..., :3].max(axis=2) < 60
    labels, _ = ndimage.label(dark)
    border = set(np.unique(np.concatenate([labels[0], labels[-1], labels[:, 0], labels[:, -1]]))) - {0}
    #only black reaching the edge is background, the badge's own black lettering stays
    keep = ndimage.binary_erosion(~np.isin(labels, list(border)), iterations=2)
    image[..., 3] = ndimage.gaussian_filter(keep.astype(np.float32), 1.2) * 255 * (image[..., 3] / 255)
    cut = Image.fromarray(image.clip(0, 255).astype(np.uint8))
    return cut.crop(cut.getbbox())


class Paint:
    def __init__(self):
        self.base = np.asarray(Image.open(SOURCE / 'car_monster_hummer_h1_livery02_occ_Out.png').convert('RGB')).astype(np.float32)
        self.mask = np.asarray(Image.open(SOURCE / 'car_monster_hummer_h1_livery02_occ_mk_Out_.png').convert('L')).astype(np.float32) / 255
        self.clean = self.base.copy()
        self.lum = self.base.mean(axis=2)
        self.erase(STENCILS)
        self.untape()

    def erase(self, boxes):
        for x0, y0, x1, y1 in boxes:
            pad = 14
            region = (slice(y0 - pad, y1 + pad), slice(x0 - pad, x1 + pad))
            sub = self.clean[region]
            lum = self.lum[region]
            box = np.zeros(lum.shape, bool)
            box[pad:-pad, pad:-pad] = True
            letters = ndimage.binary_dilation(box & (lum < np.percentile(lum[~box], 50) - 22), iterations=4)
            w = (~letters).astype(np.float32)
            soft = ndimage.gaussian_filter(letters.astype(np.float32), 1.5)
            rng = np.random.default_rng(len(STENCILS) + x0)
            for c in range(3):
                fill = ndimage.gaussian_filter(sub[..., c] * w, 6) / (ndimage.gaussian_filter(w, 6) + 1e-6)
                sub[..., c] = sub[..., c] * (1 - soft) + (fill + rng.normal(0, 3.0, fill.shape)) * soft
            #the paint mask carries the letters too
            msub = self.mask[region]
            mfill = ndimage.gaussian_filter(msub * w, 6) / (ndimage.gaussian_filter(w, 6) + 1e-6)
            self.mask[region] = msub * (1 - soft) + mfill * soft
            self.clean[region] = sub

    def untape(self):
        yy, xx = np.mgrid[0:N, 0:N]
        tape = np.zeros((N, N), bool)
        for (ax, ay), (bx, by) in STRAPS:
            dx, dy = bx - ax, by - ay
            t = np.clip(((xx - ax) * dx + (yy - ay) * dy) / (dx * dx + dy * dy), 0, 1)
            tape |= (np.hypot(xx - (ax + t * dx), yy - (ay + t * dy)) < 20) & (self.lum < 120) & (self.mask > .5)
        tape = ndimage.binary_dilation(tape, iterations=3) & (self.mask > .3)
        soft = ndimage.gaussian_filter(tape.astype(np.float32), 1.5)
        w = ((~ndimage.binary_dilation(tape, iterations=2)) & (self.mask > .5)).astype(np.float32)
        rng = np.random.default_rng(7)
        for c in range(3):
            fill = ndimage.gaussian_filter(self.clean[..., c] * w, 9) / (ndimage.gaussian_filter(w, 9) + 1e-6)
            fill += rng.normal(0, 3.0, fill.shape)
            self.clean[..., c] = self.clean[..., c] * (1 - soft) + fill * soft

    def layers(self):
        lum = self.clean.mean(axis=2)
        wear = np.clip(lum / np.percentile(lum[self.mask > .8], 85), 0, 1.08)[..., None]
        return self.clean.copy(), self.mask.copy(), wear


class Livery:
    def __init__(self, pos, nrm, hits, layers, logos):
        self.pos, self.layers, self.logos = pos, layers, logos
        unique = (hits == 1) & (layers[1] > .3)
        self.views = {
            'left': unique & (nrm[..., 1] > .55),
            'right': unique & (nrm[..., 1] < -.55),
            'top': unique & (nrm[..., 2] > .55),
            'rear': unique & (nrm[..., 0] < -.55),
            'front': unique & (nrm[..., 0] > .55),
        }
        self.canvases = {}
        for view, (_, _, ur, vr) in FRAMES.items():
            size = (int((ur[1] - ur[0]) * K), int((vr[1] - vr[0]) * K))
            self.canvases[view] = Image.new('RGBA', size, (0, 0, 0, 0))

    @staticmethod
    def at(view, u, v):
        _, _, ur, vr = FRAMES[view]
        return ((u - ur[0]) * K, (vr[1] - v) * K)

    def draw(self, view):
        return ImageDraw.Draw(self.canvases[view])

    def text(self, view, u, v, words, face, size, fill, outline=None, stroke=0, shadow=None):
        image = self.canvases[view]
        layer = Image.new('RGBA', image.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(layer)
        font = ImageFont.truetype(str(FONTS / face), int(size * K))
        p = self.at(view, u, v)
        if shadow:
            d.text((p[0] + shadow[0] * K, p[1] + shadow[1] * K), words, font=font, fill=shadow[2], anchor='mm',
                   stroke_width=int(stroke * K), stroke_fill=shadow[2])
        d.text(p, words, font=font, fill=fill, anchor='mm', stroke_width=int(stroke * K), stroke_fill=outline)
        image.alpha_composite(layer)

    def decal(self, view, u, v, width, name):
        image = self.logos[name]
        w = int(width * K)
        h = int(image.height * w / image.width)
        p = self.at(view, u, v)
        self.canvases[view].alpha_composite(image.resize((w, h), Image.LANCZOS), (int(p[0] - w / 2), int(p[1] - h / 2)))

    def cap(self, view, u, v, r, ring, inner, teeth=21):
        points = []
        for i in range(teeth * 2):
            radius = r if i % 2 == 0 else r * .9
            a = 2 * math.pi * i / (teeth * 2)
            points.append(self.at(view, u + radius * math.cos(a), v + radius * math.sin(a)))
        d = self.draw(view)
        d.polygon(points, fill=ring)
        d.ellipse([self.at(view, u - r * .78, v + r * .78), self.at(view, u + r * .78, v - r * .78)], fill=inner)

    def render(self, tint):
        clean, mask, wear = self.layers
        out = np.empty_like(clean)
        out[:] = np.array(tint, np.float32)
        for view, image in self.canvases.items():
            sel = self.views[view]
            fu, fv, ur, vr = FRAMES[view]
            u = (fu(self.pos)[sel] - ur[0]) * K
            v = (vr[1] - fv(self.pos)[sel]) * K
            pixels = np.asarray(image).astype(np.float32)
            alpha = ndimage.map_coordinates(pixels[..., 3], [v, u], order=1, mode='constant') / 255
            for c in range(3):
                colour = ndimage.map_coordinates(pixels[..., c], [v, u], order=1, mode='constant')
                out[..., c][sel] = out[..., c][sel] * (1 - alpha) + colour * alpha
        m = mask[..., None]
        return (clean * (1 - m) + np.clip(out * wear, 0, 255) * m).clip(0, 255).astype(np.uint8)


def nuka(livery):
    red, white, deep = (176, 16, 28), (244, 240, 230), (92, 8, 14)
    for side, sign in (('left', -1), ('right', 1)):
        top, bottom = [], []
        for i in range(161):
            t = i / 160
            x = 175 - 360 * t
            z = 148 + 30 * t * t
            half = 1.2 + 4.5 * math.sin(math.pi * min(1, t * 1.15)) ** 1.5
            top.append(livery.at(side, sign * x, z + half))
            bottom.append(livery.at(side, sign * x, z - half))
        livery.draw(side).polygon(top + bottom[::-1], fill=white)
        livery.text(side, -24 * sign, 164, 'Nuka-Cola', 'MAGNETOB.TTF', 21, white, deep, .9, (1.1, 1.1, deep + (255,)))
        livery.cap(side, -150 * sign, 196, 19, white, red)
        livery.text(side, -150 * sign, 196, 'Nuka', 'MAGNETOB.TTF', 11, white, deep, .5)
    d = livery.draw('top')
    for offset in (-40, 40):
        d.rectangle([livery.at('top', offset - 4.5, 160), livery.at('top', offset + 4.5, -180)], fill=white)
    livery.decal('top', 0, 55, 68, 'nuka')
    livery.text('rear', 0, 180.5, 'Nuka-Cola', 'MAGNETOB.TTF', 13, white, deep, .6, (.8, .8, deep + (255,)))
    return livery.render(red)


def sunset(livery):
    mustard, brick, black = (232, 180, 80), (165, 47, 36), (26, 22, 20)
    for side, sign in (('left', -1), ('right', 1)):
        d = livery.draw(side)
        d.rectangle([livery.at(side, -240, 159), livery.at(side, 240, 60)], fill=brick)
        d.rectangle([livery.at(side, -240, 161), livery.at(side, 240, 159)], fill=black)
        livery.decal(side, -138 * sign, 198, 52, 'sunset')
    livery.decal('top', 0, 50, 128, 'sunset')
    d = livery.draw('top')
    for offset in (-58, 58):
        d.rectangle([livery.at('top', offset - 3, -40), livery.at('top', offset + 3, -180)], fill=brick)
    livery.text('rear', 0, 181, 'SUNSET', 'ROCKB.TTF', 14, black)
    return livery.render(mustard)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def windows(path):
    return subprocess.run(['wslpath', '-w', str(path)], check=True, capture_output=True, text=True).stdout.strip()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--no-dds', action='store_true')
    args = parser.parse_args()
    pos, nrm, hits = bake()
    paint = Paint()
    default = paint.layers()
    paint.erase(FILLER_WARNING)
    sponsor = paint.layers()
    logos = {'nuka': logo('nuka_roundel.png'), 'sunset': logo('sunset_badge.png')}
    textures = {
        'hummer_paint_d': Livery(pos, nrm, hits, default, logos).render((236, 234, 228)),
        'hummer_nuka_paint_d': nuka(Livery(pos, nrm, hits, sponsor, logos)),
        'hummer_sunset_paint_d': sunset(Livery(pos, nrm, hits, sponsor, logos)),
    }
    PNG.mkdir(parents=True, exist_ok=True)
    report = {}
    for stem, pixels in textures.items():
        png = PNG / (stem + '.png')
        Image.fromarray(pixels).save(png)
        report[stem] = {'png_sha256': sha(png)}
        if not args.no_dds:
            subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0', '-f', 'BC1_UNORM',
                            '-o', windows(DDS), windows(png)], check=True, capture_output=True)
            report[stem]['dds_sha256'] = sha(DDS / (stem + '.dds'))
        print(stem, report[stem])
    REPORT.write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
