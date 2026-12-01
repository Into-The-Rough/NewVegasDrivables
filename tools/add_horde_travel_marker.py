#!/usr/bin/env python3
"""Add a persistent travel marker without regenerating the arena's repaired terrain/navmesh."""
import json
import hashlib
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ARRIVAL, TRAVEL, CELL = 0x01000802, 0x01000804, 0x01000801


def add_marker(raw):
    found = {}
    def scan(data):
        pos = 0
        while pos < len(data):
            size, = struct.unpack_from('<I', data, pos+4)
            if data[pos:pos+4] == b'GRUP':
                scan(data[pos+24:pos+size]); pos += size
            else:
                fid, = struct.unpack_from('<I', data, pos+12)
                if fid in (ARRIVAL, TRAVEL): found[fid] = data[pos:pos+24+size]
                pos += 24+size
    scan(raw)
    if TRAVEL in found: return raw
    body = found[ARRIVAL][24:]
    pos=0; transform=None
    while pos < len(body):
        size, = struct.unpack_from('<H',body,pos+4)
        if body[pos:pos+4] == b'DATA': transform=body[pos+6:pos+6+size]
        pos += 6+size
    assert transform is not None and len(transform)==24
    def sub(tag,data): return tag+struct.pack('<H',len(data))+data
    body=sub(b'EDID',b'MDHTravelArrival\0')+sub(b'NAME',struct.pack('<I',0x3B))+sub(b'DATA',transform)
    marker=struct.pack('<4sIIIIHH',b'REFR',len(body),0x400,TRAVEL,0,15,0)+body
    inserts=0
    def rebuild(data):
        nonlocal inserts
        out=bytearray();pos=0
        while pos < len(data):
            size, = struct.unpack_from('<I',data,pos+4)
            header=bytearray(data[pos:pos+24])
            if header[:4] == b'GRUP':
                body=rebuild(data[pos+24:pos+size])
                label,kind=struct.unpack_from('<Ii',header,8)
                if kind==8 and label==CELL: body+=marker;inserts+=1
                struct.pack_into('<I',header,4,24+len(body));out+=header+body;pos+=size
            else:
                body=bytearray(data[pos+24:pos+24+size])
                if header[:4] == b'TES4':
                    assert body[:4]==b'HEDR'
                    count,=struct.unpack_from('<I',body,10)
                    struct.pack_into('<I',body,10,count+1)
                out+=header+body;pos+=24+size
        return bytes(out)
    result=rebuild(raw)
    assert inserts==1, 'persistent cell needs exactly one group 8'
    return result


if __name__=='__main__':
    plugin=ROOT/'content/drivein-horde/MojaveHorde.esm'
    original=plugin.read_bytes()
    patched=add_marker(original)
    plugin.write_bytes(patched)
    report=plugin.parent/'build_report.json'
    data=json.loads(report.read_text());data['plugin_sha256']=hashlib.sha256(plugin.read_bytes()).hexdigest()
    if patched!=original: data['record_counts']['REFR']+=1
    data['travel_marker']='01000804'
    report.write_text(json.dumps(data,indent=2)+'\n')
