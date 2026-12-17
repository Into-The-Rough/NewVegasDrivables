"""Checks shipped arena records and assets, including the script reference table and navmesh map."""
from pathlib import Path
import hashlib
import json
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from embed_world import Remapper, FORM_FIELDS, source_range
from add_horde_travel_marker import add_marker
from repair_horde_scripts import repair, own_script, USE_SCRIPT


def nav_parents(raw, world=0, cell=0):
    pos = 0
    while pos < len(raw):
        sig, size = struct.unpack_from('<4sI', raw, pos)
        if sig == b'GRUP':
            owner, group = struct.unpack_from('<II', raw, pos + 8)
            yield from nav_parents(raw[pos+24:pos+size], owner if group == 1 else world,
                                   owner if group == 6 else cell)
            pos += size
        else:
            if sig == b'NAVM':
                yield struct.unpack_from('<I', raw, pos+12)[0], (world, cell)
            pos += 24 + size
        assert 0 < size and pos <= len(raw)


def records(raw):
    pos = 0
    while pos < len(raw):
        sig = raw[pos:pos+4].decode('ascii')
        size, = struct.unpack_from('<I', raw, pos+4)
        if sig == 'GRUP':
            yield from records(raw[pos+24:pos+size])
            pos += size
        else:
            flags, fid = struct.unpack_from('<II', raw, pos+8)
            assert not flags & 0x40000
            yield sig, fid, raw[pos+24:pos+24+size]
            pos += 24+size
    assert pos == len(raw)


def subs(body):
    pos = 0
    while pos < len(body):
        tag = body[pos:pos+4].decode('ascii')
        size, = struct.unpack_from('<H', body, pos+4)
        assert tag != 'XXXX'
        yield tag, body[pos+6:pos+6+size]
        pos += 6+size
    assert pos == len(body)


raw = (ROOT/'content/drivein-horde/MojaveHorde.esm').read_bytes()
source = list(records(raw))
master = (ROOT/'dist/New Vegas Drivables.esm').read_bytes()
shipped = list(records(master))
original_parents = dict(nav_parents(raw))
shipped_parents = dict(nav_parents(master))
for pool, offset in [(source, 0), (shipped, 0x300000)]:
    creatures = [(fid, dict(subs(body))) for sig,fid,body in pool
                 if sig == 'CREA' and 0x01000910+offset <= fid <= 0x01000915+offset]
    assert len(creatures) == 6
    for fid, fields in creatures:
        assert fields['SCRI'] == struct.pack('<I', 0x0100090E+offset)
        assert not struct.unpack_from('<H', fields['ACBS'], 22)[0] & USE_SCRIPT, hex(fid)
assert repair(raw) == raw
template = bytes.fromhex('480220003200000005000000000064000000fac323003f03')
assert own_script(template) == template[:-2]+bytes.fromhex('3f01')
assert own_script(own_script(template)) == own_script(template)
by_id = {fid:(sig,body) for sig,fid,body in shipped}
assert len(by_id) == len(shipped), 'duplicate form ids'
masters = [data.rstrip(b'\0') for tag,data in subs(by_id[0][1]) if tag == 'MAST']
assert masters == [b'FalloutNV.esm']
assert sum(sig == 'NAVI' for sig,_,_ in shipped) == 1
navi = list(subs(by_id[0x14B92][1]))
nav_infos = {struct.unpack_from('<I', data, 4)[0]:data for tag,data in navi if tag == 'NVMI'}
nav_connections = {struct.unpack_from('<I', data)[0]:data for tag,data in navi if tag == 'NVCI'}
_,own,low,high = source_range(raw)
remap = Remapper(own, low, high, 0x300000)
count=0
for sig,fid,body in source:
    if sig == 'TES4': continue
    if sig == 'NAVI':
        for tag,data in subs(body):
            changed = remap.map_sub(sig,tag,data)
            if tag == 'NVMI':
                nav, parent = struct.unpack_from('<II', data, 4)
                world, cell = original_parents[nav]
                assert world and cell and parent == cell
                target = remap.map_id(nav)
                assert shipped_parents[target] == (remap.map_id(world), remap.map_id(cell))
                #exterior NVMI identifies the worldspace even when its source names the cell
                expected = changed[:8] + struct.pack('<I', remap.map_id(world)) + changed[12:]
                assert expected == nav_infos[target]
            elif tag == 'NVCI': assert changed == nav_connections[struct.unpack_from('<I',changed)[0]]
        continue
    target_sig, target_body = by_id[remap.map_id(fid)]
    assert sig == target_sig
    before, after = list(subs(body)), list(subs(target_body))
    assert len(before) == len(after)
    for (tag,data),(new_tag,new_data) in zip(before,after):
        assert tag == new_tag
        if fid == 0x01000900 and tag == 'FLTV': assert struct.unpack('<f',new_data)[0] == 0
        else: assert remap.map_sub(sig,tag,data) == new_data, (sig,hex(fid),tag)
        if tag == 'SCDA': assert data == new_data, 'script bytecode must use the remapped reference table unchanged'
    count+=1
assert not remap.unknown
#independent xEdit contracts: creature reach/turn/weight are not form ids; script local indexes are not refs
for tag,data in [('RNAM',b'\x01'),('TNAM',struct.pack('<f',90)),('WNAM',struct.pack('<f',2))]:
    assert remap.map_sub('CREA',tag,data)==data
assert remap.map_sub('SCPT','SCRV',struct.pack('<I',0x01000900))==struct.pack('<I',0x01000900)
assert remap.map_sub('SCPT','SCRO',struct.pack('<I',0x01000900))==struct.pack('<I',0x01300900)
assert remap.map_sub('LVLC','LVLO',struct.pack('<III',1,0x01000910,1))==struct.pack('<III',1,0x01300910,1)
assert remap.map_sub('CREA','PNAM',struct.pack('<I',0x01000910))==struct.pack('<I',0x01300910)
for tag in ['BNAM','RNAM','\x00IAD','TIAD']:
    data=struct.pack('<IIII',0x01000900,2,3,4)
    assert remap.map_sub('IMAD',tag,data)==data
assert len([fid for sig,fid,_ in source if sig=='NAVM'])==179
#keep the original COC marker and use a separate persistent reference for travel
arrival=next((body for sig,fid,body in source if fid==0x01000802))
assert dict(subs(arrival))['NAME']==struct.pack('<I',0x32)
assert add_marker(raw)==raw, 'marker upgrade must be idempotent'

def marker_contract(data, wanted, cell, world, path=()):
    pos=0
    while pos<len(data):
        size,=struct.unpack_from('<I',data,pos+4)
        if data[pos:pos+4]==b'GRUP':
            label,kind=struct.unpack_from('<Ii',data,pos+8)
            found=marker_contract(data[pos+24:pos+size],wanted,cell,world,path+((kind,label),))
            if found is not None: return found
            pos+=size
        else:
            flags,fid=struct.unpack_from('<II',data,pos+8)
            if fid==wanted:
                assert data[pos:pos+4]==b'REFR' and flags & 0x400
                assert (1,world) in path and path[-1]==(8,cell)
                return dict(subs(data[pos+24:pos+24+size]))
            pos+=24+size

for data,offset in [(raw,0),((ROOT/'dist/New Vegas Drivables.esm').read_bytes(),0x300000)]:
    travel=marker_contract(data,0x01000804+offset,0x01000801+offset,0x01000800+offset)
    assert travel is not None
    assert travel['NAME']==struct.pack('<I',0x3B)
    assert travel['EDID']==b'MDHTravelArrival\0'
    assert travel['DATA']==dict(subs(arrival))['DATA']
report=json.loads((ROOT/'dist/world_blobs/mojave_horde.json').read_text())
assets=report['assets']
assert len(assets)==675
for rel,digest in assets.items():
    assert hashlib.sha256((ROOT/'mod'/rel).read_bytes()).hexdigest()==digest,rel
for folder in ['meshes','textures','lodsettings']:
    for path in (ROOT/'content/drivein-horde'/folder).rglob('*'):
        if path.is_file():
            rel=path.relative_to(ROOT/'content/drivein-horde').as_posix()
            assert rel in assets and path.read_bytes()==(ROOT/'mod'/rel).read_bytes(),rel
print(f'horde content: {count} records, 179 navmeshes, merged NAVI, bytecode/reference tables and {len(assets)} assets passed')
