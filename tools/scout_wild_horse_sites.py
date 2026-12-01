"""Read-only terrain, navmesh and reference survey around the requested herd areas."""
import contextlib
import io
import json
import math
import struct
import sys
from functools import lru_cache
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = ['/mnt/d/plugins/dialogue-editor', '/mnt/d/plugins/esp-mcp-server']
from esp_parser import PluginFile
from worldgen.land import decode_vhgt

GAME = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
MO = Path('/mnt/d/Modding/VNV')
PROFILE = MO / 'profiles/Viva New Vegas Extended'
PINS = [(-62751, -34420), (45256, -8615), (-85062, 91603)]
WORLD = ('falloutnv.esm', 0xDA726)
OUTPUT = ROOT / 'build/wild-horse-scout'


def key(plugin, fid):
    index = fid >> 24
    return ((plugin.masters[index] if index < len(plugin.masters) else plugin.filename).lower(), fid & 0xFFFFFF)


def keystr(value):
    return f'{value[0]}|{value[1]:06X}'


class Survey:
    def __init__(self):
        names = [n.strip().lstrip('*') for n in (PROFILE/'plugins.txt').read_text().splitlines() if n.strip() and not n.startswith('#')]
        mods = [n[1:] for n in (PROFILE/'modlist.txt').read_text().splitlines() if n.startswith('+')]
        providers = {}
        for folder in [MO/'overwrite', *[MO/'mods'/m for m in mods], GAME]:
            if not folder.is_dir(): continue
            for path in folder.iterdir():
                if path.suffix.lower() in ('.esm', '.esp'): providers.setdefault(path.name.lower(), path)
        self.plugins = []
        self.cache = {}
        self.missing = []
        self.winning = {}
        self.cell_children = {}
        self.cell_land = {}
        self.world_cells = set()
        for name in names:
            path = providers.get(name.lower())
            if not path:
                self.missing.append(name)
                continue
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()): p = PluginFile(str(path))
            self.plugins.append(p)
            for fid in p.records: self.winning[key(p, fid)] = (p, fid)
            for world, cells in p.worldspace_cells.items():
                if key(p, world) == WORLD: self.world_cells.update(key(p, c) for c in cells)
            for cell, children in p.cell_children.items():
                self.cell_children.setdefault(key(p, cell), set()).update(key(p, c) for c in children)
            for cell, land in p.cell_land.items(): self.cell_land[key(p, cell)] = key(p, land)
        self.prefetch(self.world_cells)
        self.grid = {}
        self.cell_grid = {}
        for cell in self.world_cells:
            p, fid, r, subs = self.read(cell)
            if 'XCLC' in subs and not r.flags & (0x20 | 0x400):
                xy = struct.unpack_from('<ii', subs['XCLC'])
                self.grid[xy] = cell
                self.cell_grid[cell] = xy
        print(f'Loaded {len(self.plugins)} active plugins; missing={self.missing}', flush=True)

    def prefetch(self, identities):
        groups = {}
        for identity in identities:
            if identity in self.cache or identity not in self.winning: continue
            p, fid = self.winning[identity]
            groups.setdefault(p, []).append(fid)
        for p, ids in groups.items():
            for fid, (r, subs) in p.read_records_batch(ids).items():
                self.cache[key(p, fid)] = (p, fid, r, {s.type:s.data for s in subs})

    def read(self, identity):
        if identity not in self.cache: self.prefetch([identity])
        return self.cache[identity]

    @lru_cache(None)
    def heights(self, grid):
        cell = self.grid.get(grid)
        land = self.cell_land.get(cell)
        if not land: return None
        p, fid, r, s = self.read(land)
        if r.flags & 0x20 or 'VHGT' not in s: return None
        return np.array(decode_vhgt(s['VHGT'])[1])

    def height(self, x, y):
        grid = math.floor(x/4096), math.floor(y/4096)
        h = self.heights(grid)
        if h is None: return float('nan')
        fx, fy = x/128-grid[0]*32, y/128-grid[1]*32
        ix, iy = int(fx), int(fy)
        tx, ty = fx-ix, fy-iy
        return float(h[iy,ix]*(1-tx)*(1-ty)+h[iy,ix+1]*tx*(1-ty)+h[iy+1,ix]*(1-tx)*ty+h[iy+1,ix+1]*tx*ty)

    @lru_cache(None)
    def base(self, identity):
        if identity not in self.winning: return {'identity':keystr(identity), 'missing':True}
        p, fid, r, s = self.read(identity)
        result = {'identity':keystr(identity), 'type':r.type, 'edid':r.edid, 'name':r.full_name,
                  'plugin':p.filename, 'model':s.get('MODL', b'').rstrip(b'\0').decode(errors='replace')}
        if 'OBND' in s: result['bounds'] = list(struct.unpack('<6h', s['OBND']))
        if 'AIDT' in s: result['ai'] = s['AIDT'].hex()
        if 'ACBS' in s: result['actor_flags'] = struct.unpack_from('<I', s['ACBS'])[0]
        if r.type in ('LVLC','LVLN'):
            entries = []
            for entry in p.read_record(fid)[1]:
                if entry.type == 'LVLO' and len(entry.data)>=8:
                    level, form = struct.unpack_from('<H2xI', entry.data)
                    entries.append({'level':level, 'base':keystr(key(p,form))})
            result['entries'] = entries
        return result

    def site(self, index, pin):
        x, y = pin
        local = {cell for grid, cell in self.grid.items() if abs((grid[0]+.5)*4096-x)<14500 and abs((grid[1]+.5)*4096-y)<14500}
        persistent = {c for c in self.world_cells if self.read(c)[2].flags & 0x400}
        children = set().union(*(self.cell_children.get(c,set()) for c in local|persistent))
        self.prefetch(children)
        bases = set()
        for identity in children:
            p, fid, r, s = self.read(identity)
            if r.type in ('REFR','ACRE','ACHR') and len(s.get('NAME',b'')) == 4:
                bases.add(key(p, struct.unpack('<I',s['NAME'])[0]))
        self.prefetch(bases)
        self.prefetch(self.cell_land[c] for c in local if c in self.cell_land)
        refs, navs = [], []
        for identity in children:
            p, fid, r, s = self.read(identity)
            if r.flags & 0x20: continue
            if r.type == 'NAVM' and 'NVVX' in s and 'NVTR' in s:
                vertices = np.array(list(struct.iter_unpack('<3f',s['NVVX'])))
                triangles = list(struct.iter_unpack('<3H3h2H',s['NVTR']))
                if len(vertices):
                    navs.append({'id':keystr(identity),'plugin':p.filename,'vertices':vertices.tolist(),'triangles':triangles})
                continue
            if r.type not in ('REFR','ACRE','ACHR') or len(s.get('DATA',b''))!=24 or 'NAME' not in s: continue
            pose = struct.unpack('<6f',s['DATA'])
            distance = math.hypot(pose[0]-x, pose[1]-y)
            if distance>12000: continue
            base = self.base(key(p,struct.unpack('<I',s['NAME'])[0]))
            row={'id':keystr(identity),'ref_id':f'{fid:08X}','plugin':p.filename,'type':r.type,'edid':r.edid,
                 'name':r.full_name,'pose':list(pose),'distance':round(distance,2),'base':base,
                 'flags':r.flags,'scale':struct.unpack('<f',s.get('XSCL',struct.pack('<f',1)))[0]}
            for tag in ('XESP','XTEL','XOWN','XEMI','XEZN','XRDS','XRAD','XPRM'):
                if tag in s: row[tag]=s[tag].hex()
            refs.append(row)
        refs.sort(key=lambda r:r['distance'])
        grid = math.floor(x/4096), math.floor(y/4096)
        cell=self.grid.get(grid)
        _,_,cr,_=self.read(cell)
        lands={str(g): {'id':keystr(self.cell_land[c]),'plugin':self.read(self.cell_land[c])[0].filename,'heights':self.heights(g).tolist()} for g,c in self.grid.items() if c in local and c in self.cell_land and self.heights(g) is not None}
        result={'herd':index+1,'pin':[x,y],'cell':keystr(cell),'cell_edid':cr.edid,'grid':list(grid),'z':self.height(x,y),'land':lands,'refs':refs,'navmeshes':navs}
        OUTPUT.mkdir(parents=True,exist_ok=True)
        (OUTPUT/f'site{index+1}.json').write_text(json.dumps(result))
        return result


def main():
    survey=Survey()
    reports=[]
    for i,pin in enumerate(PINS):
        site=survey.site(i,pin)
        print(f'HERD {i+1} cell {site["cell"]} {site["cell_edid"]} LAND z={site["z"]:.2f} refs={len(site["refs"])} navmeshes={len(site["navmeshes"])}',flush=True)
        for row in [r for r in site['refs'] if r['type'] in ('ACRE','ACHR') or 'XMRK' in survey.read(tuple([r['id'].split('|')[0],int(r['id'].split('|')[1],16)]))[3]][:24]:
            print(' ',row['id'],row['type'],row['base'].get('edid'),round(row['distance']),row['pose'][:3], 'flags',hex(row['flags']),flush=True)
        reports.append({k:site[k] for k in ('herd','pin','cell','cell_edid','grid','z')})
    (OUTPUT/'summary.json').write_text(json.dumps({'sites':reports,'missing_plugins':survey.missing,'plugin_paths':[p.filepath for p in survey.plugins]},indent=2))

if __name__=='__main__':main()
