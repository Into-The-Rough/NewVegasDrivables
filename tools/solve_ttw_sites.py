#!/usr/bin/env python3
"""Find a parking spot for each Tale of Two Wastelands runtime site: level ground near the site's map marker, clear of
every placed object's bounds, above the water. Reads the Best of Times load order and prints [WorldSites] rows."""
import json
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scout_wild_horse_sites as survey_module

ROOT = Path(__file__).resolve().parents[1]
survey_module.MO = Path('/mnt/d/Modding/The Best of Times')
survey_module.PROFILE = survey_module.MO / 'profiles/Default'
survey_module.WORLD = ('fallout3.esm', 0x07EA1F)
OUTPUT = ROOT / 'build/ttw-sites'

#name, vehicle editor id, half extents and height from the base OBND, map marker anchor
VEHICLES = {'DrvRustyBicycle': (70, 20, 78), 'DrvSkateboard': (36, 18, 24), 'DrvUnicycle': (30, 17, 85),
            'DrvWheelchair': (52, 33, 97), 'DrvHopper': (28, 28, 73), 'DrvPogo': (15, 9, 92), 'DrvCartWooden': (62, 173, 107)}
#the wooden cart's bounds run -76 to 270 along y, its box centre sits 97 ahead of the origin
CENTRE_OFFSET = {'DrvCartWooden': 97}
SITES = [
    ('SpringvaleBicycle', 'DrvRustyBicycle', -7218, -13203),
    ('SpringvaleSchoolSkateboard', 'DrvSkateboard', -1672, -4337),
    ('BigTownSkateboard', 'DrvSkateboard', -15488, 16418),
    ('LittleLamplightPogo', 'DrvPogo', -104480, 10921),
    ('SuperDuperMartHopper', 'DrvHopper', 20125, -17747),
    ('CanterburyUnicycle', 'DrvUnicycle', 73965, 46036),
    ('CanterburyCart', 'DrvCartWooden', 73965, 46036),
    ('TenpennyWheelchair', 'DrvWheelchair', -63562, -70106),
    ('RivetCityWheelchair', 'DrvWheelchair', 77583, -69073),
    ('ArefuBicycle', 'DrvRustyBicycle', -43384, 28505),
    ('AndaleBicycle', 'DrvRustyBicycle', -16752, -68960),
]
MARGIN = 48.0
LEVEL = 20.0
MIN_RING, MAX_RING, RING_STEP = 150.0, 2500.0, 50.0
SKIP_TYPES = {'ACHR', 'ACRE', 'PGRE', 'PMIS', 'PBEA', 'PFLA', 'PCBE', 'PARW'}


def obb_overlap(a, b):
    """2D separating axis test, each box (cx, cy, hx, hy, yaw)."""
    def axes(box):
        c, s = math.cos(box[4]), math.sin(box[4])
        return [(c, s), (-s, c)]
    def project(box, axis):
        c, s = math.cos(box[4]), math.sin(box[4])
        centre = box[0] * axis[0] + box[1] * axis[1]
        radius = abs(box[2] * (c * axis[0] + s * axis[1])) + abs(box[3] * (-s * axis[0] + c * axis[1]))
        return centre - radius, centre + radius
    for axis in axes(a) + axes(b):
        lo1, hi1 = project(a, axis)
        lo2, hi2 = project(b, axis)
        if hi1 < lo2 or hi2 < lo1:
            return False
    return True


class Obstacles:
    def __init__(self, survey):
        self.survey = survey
        self.persistent = [c for c in survey.world_cells if c not in survey.cell_grid]
        world = survey.read(survey_module.WORLD)
        dnam = world[3].get('DNAM')
        self.default_water = struct.unpack_from('<ff', dnam)[1] if dnam and len(dnam) >= 8 else -1e9

    def boxes_near(self, x, y, reach):
        survey = self.survey
        cells = set()
        gx, gy = math.floor(x / 4096), math.floor(y / 4096)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                cell = survey.grid.get((gx + dx, gy + dy))
                if cell:
                    cells.add(cell)
        refs = set()
        for cell in list(cells) + self.persistent:
            refs.update(survey.cell_children.get(cell, ()))
        survey.prefetch(refs)
        boxes = []
        for ref in refs:
            try:
                p, fid, record, subs = survey.read(ref)
            except KeyError:
                continue
            if record.type in SKIP_TYPES or record.flags & 0x20 or 'NAME' not in subs or 'DATA' not in subs:
                continue
            px, py, pz, rx, ry, rz = struct.unpack_from('<6f', subs['DATA'])
            if abs(px - x) > reach + 2000 or abs(py - y) > reach + 2000:
                continue
            base = survey_module.key(p, struct.unpack('<I', subs['NAME'])[0])
            if base not in survey.winning:
                continue
            bp, bfid, brecord, bsubs = survey.read(base)
            if 'OBND' not in bsubs:
                continue
            x1, y1, z1, x2, y2, z2 = struct.unpack('<6h', bsubs['OBND'])
            if x1 == x2 or y1 == y2 or (brecord.edid or '').lower().startswith('fx'):
                continue
            scale = struct.unpack('<f', subs['XSCL'])[0] if 'XSCL' in subs else 1.0
            cx, cy = (x1 + x2) / 2 * scale, (y1 + y2) / 2 * scale
            c, s = math.cos(-rz), math.sin(-rz)
            boxes.append((px + cx * c - cy * s, py + cx * s + cy * c, (x2 - x1) / 2 * scale, (y2 - y1) / 2 * scale, -rz,
                          pz + z1 * scale, pz + z2 * scale, brecord.edid or brecord.type))
        return boxes

    def water_at(self, x, y):
        cell = self.survey.grid.get((math.floor(x / 4096), math.floor(y / 4096)))
        if cell:
            subs = self.survey.read(cell)[3]
            if 'XCLW' in subs:
                water = struct.unpack('<f', subs['XCLW'])[0]
                #a cell without water of its own stores FLT_MAX
                if water < 1e30:
                    return water
        return self.default_water


def solve(survey, obstacles, name, vehicle, ax, ay):
    hx, hy, height = VEHICLES[vehicle]
    offset = CENTRE_OFFSET.get(vehicle, 0)
    boxes = obstacles.boxes_near(ax, ay, MAX_RING)
    ring = MIN_RING
    while ring <= MAX_RING:
        for step in range(0, 360, 10):
            bearing = math.radians(step)
            x, y = ax + ring * math.sin(bearing), ay + ring * math.cos(bearing)
            for turn in (90, 0, 45, 135):
                yaw = (bearing + math.radians(turn)) % (2 * math.pi)
                #the game's heading turns clockwise from north, a box yaw counter-clockwise from east
                fx, fy = math.sin(yaw), math.cos(yaw)
                cx, cy = x + fx * offset, y + fy * offset
                corners = [(cx + fx * dy + fy * dx, cy + fy * dy - fx * dx) for dx in (-hx, 0, hx) for dy in (-hy, 0, hy)]
                heights = [survey.height(px, py) for px, py in corners]
                if any(math.isnan(h) for h in heights) or max(heights) - min(heights) > LEVEL:
                    continue
                ground = max(heights)
                if ground < obstacles.water_at(x, y) + 16:
                    continue
                footprint = (cx, cy, hx + MARGIN, hy + MARGIN, math.atan2(fy, fx) - math.pi / 2)
                hit = next((b for b in boxes if b[5] < ground + height and b[6] > ground - 8 and obb_overlap(footprint, b)), None)
                if hit:
                    continue
                return dict(name=name, vehicle=vehicle, x=round(x, 1), y=round(y, 1), z=round(ground + 2, 1),
                            heading=round(yaw, 4), ring=ring, level=round(max(heights) - min(heights), 1), anchor=[ax, ay])
        ring += RING_STEP
    return dict(name=name, vehicle=vehicle, failed=True, anchor=[ax, ay])


def main():
    survey = survey_module.Survey()
    obstacles = Obstacles(survey)
    results = [solve(survey, obstacles, *site) for site in SITES]
    OUTPUT.mkdir(parents=True, exist_ok=True)
    (OUTPUT / 'sites.json').write_text(json.dumps(results, indent=1) + '\n')
    for r in results:
        if r.get('failed'):
            print(f';{r["name"]}: no clear level spot within {MAX_RING:.0f} of {r["anchor"]}')
        else:
            print(f'{r["name"]}=Wasteland,{r["vehicle"]},{r["x"]},{r["y"]},{r["z"]},{r["heading"]}'
                  f'  ;{r["ring"]:.0f} from the marker, level within {r["level"]}')


if __name__ == '__main__':
    main()
