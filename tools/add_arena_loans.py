"""Author the Thunderdome loans, their parking markers, the skatepark's BMX and the arrival's Fusion Flea in the embedded world."""
import hashlib
import json
import math
import struct
from pathlib import Path

from make_esp import blob_records, build_esp, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
PLANE, TRUCK, TRUCK_MARKER, PLANE_MARKER = 0x01030DA0, 0x01030F00, 0x01030F01, 0x01030F02
#the skatepark's board is the world generator's own ref, its marker follows wherever the park stands it
BOARD, BOARD_MARKER = 0x01030EDD, 0x01030F04
#the skatepark bmx stands near the bicycle and has no loan marker
BMX, BMX_BASE = 0x01030F05, 0x01000E4B
#a fusion flea parked east of the arrival, no loan either
FLEA, FLEA_BASE = 0x01030F06, 0x01000E17
WORLD = 0x01030801


def sub(kind, data):
    return kind.encode() + struct.pack('<H', len(data)) + data


def record(fid, edid, base, pose):
    body = sub('EDID', edid.encode() + b'\0') + sub('NAME', struct.pack('<I', base)) + sub('DATA', struct.pack('<6f', *pose))
    return b'REFR' + struct.pack('<IIIIHH', len(body), 0x400, fid, 0, 15, 0) + body


def author(data):
    plane_pose = None
    board_pose = None
    bicycle_pose = None
    persistent = None
    ids = {fid for _, fid in blob_records(data)}
    names = {PLANE: b'TDStuntBiplaneREF\0', TRUCK: b'TDMonsterTruckLoanREF\0',
             TRUCK_MARKER: b'TDMonsterTruckParkingREF\0', PLANE_MARKER: b'TDBiplaneParkingREF\0',
             BOARD: b'TDSkateparkBoardREF\0', BOARD_MARKER: b'TDSkateboardParkingREF\0', BMX: b'TDSkateparkBmxREF\0',
             FLEA: b'DrvFusionFleaThunderdomeREF\0'}

    def field(pos, size, kind):
        at = pos + 24
        while at < pos + 24 + size:
            tag, n = struct.unpack_from('<4sH', data, at)
            if tag == kind:
                return data[at + 6:at + 6 + n]
            at += 6 + n
        return None

    def find(start, end, parent=0):
        nonlocal plane_pose, board_pose, bicycle_pose, persistent
        pos = start
        while pos < end:
            sig = data[pos:pos + 4]
            size = struct.unpack_from('<I', data, pos + 4)[0]
            if sig == b'GRUP':
                label, kind = struct.unpack_from('<II', data, pos + 8)
                find(pos + 24, pos + size, pos if kind == 8 else parent)
                pos += size
            else:
                fid = struct.unpack_from('<I', data, pos + 12)[0]
                if fid in names:
                    assert sig == b'REFR' and data[pos + 24:pos + 28] == b'EDID'
                    length = struct.unpack_from('<H', data, pos + 28)[0]
                    assert data[pos + 30:pos + 30 + length] == names[fid], f'loan FormID collision: {fid:08X}'
                if fid == PLANE:
                    assert sig == b'REFR' and struct.unpack_from('<I', data, pos + 8)[0] == 0x400
                    persistent = parent
                    plane_pose = struct.unpack('<6f', field(pos, size, b'DATA'))
                if fid == BOARD:
                    assert sig == b'REFR' and struct.unpack_from('<I', data, pos + 8)[0] == 0x400
                    assert struct.unpack('<I', field(pos, size, b'NAME'))[0] == 0x01000AEF, 'the park board is a skateboard'
                    board_pose = struct.unpack('<6f', field(pos, size, b'DATA'))
                if sig == b'REFR' and field(pos, size, b'EDID') == b'TDSkateparkBicycleREF\0':
                    bicycle_pose = struct.unpack('<6f', field(pos, size, b'DATA'))
                pos += size + 24
        assert pos == end

    find(0, len(data))
    assert plane_pose and board_pose and bicycle_pose and persistent is not None
    #the existing pitch and height put all three wheels on the flat arena floor
    plane_pose = (34368.0, 17700.0, *plane_pose[2:])
    truck_pose = (31918.0, 17400.0, 4.0, 0.0, 0.0, 1.5 * math.pi)
    bmx_xy = tuple(b + 0.85 * (b - a) for a, b in zip(board_pose[:2], bicycle_pose[:2]))
    bmx_pose = (*bmx_xy, *bicycle_pose[2:])
    replacements = {
        PLANE: record(PLANE, 'TDStuntBiplaneREF', 0x01000CCC, plane_pose),
        TRUCK: record(TRUCK, 'TDMonsterTruckLoanREF', 0x01000CDA, truck_pose),
        TRUCK_MARKER: record(TRUCK_MARKER, 'TDMonsterTruckParkingREF', 0x34, truck_pose),
        PLANE_MARKER: record(PLANE_MARKER, 'TDBiplaneParkingREF', 0x34, plane_pose),
        BOARD_MARKER: record(BOARD_MARKER, 'TDSkateboardParkingREF', 0x34, board_pose),
        BMX: record(BMX, 'TDSkateparkBmxREF', BMX_BASE, bmx_pose),
        FLEA: record(FLEA, 'DrvFusionFleaThunderdomeREF', FLEA_BASE, (33128.0, 16670.0, 4.0, 0.0, 0.0, 0.5 * math.pi)),
    }

    def rewrite(start, end):
        parts, pos = [], start
        while pos < end:
            size = struct.unpack_from('<I', data, pos + 4)[0]
            if data[pos:pos + 4] == b'GRUP':
                body = rewrite(pos + 24, pos + size)
                if pos == persistent:
                    body += b''.join(value for fid, value in replacements.items() if fid not in ids)
                parts.append(b'GRUP' + struct.pack('<I', len(body) + 24) + data[pos + 8:pos + 24] + body)
                pos += size
            else:
                fid = struct.unpack_from('<I', data, pos + 12)[0]
                parts.append(replacements.get(fid, data[pos:pos + size + 24]))
                pos += size + 24
        return b''.join(parts)

    return rewrite(0, len(data))


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    entry = next(e for g in manifest['groups'] for e in g.get('blobs', []) if e['path'] == 'dist/world_blobs/thunderdome_WRLD.bin')
    blob = ROOT / entry['path']
    original = blob.read_bytes()
    assert hashlib.sha256(original).hexdigest() == entry['sha256']
    data = author(original)
    write_atomic(blob, data)
    entry['sha256'] = hashlib.sha256(data).hexdigest()
    entry['records'] = sum(1 for _ in blob_records(data))
    lows = [fid & 0xFFFFFF for _, fid in blob_records(data) if fid >> 24 == 1]
    entry['low_range'] = [min(lows), max(lows)]
    update_metadata(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    output = build_esp(manifest)
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', output)
    report_path = ROOT / 'dist/world_blobs/thunderdome.json'
    report = json.loads(report_path.read_text())
    report['blobs']['WRLD'] = dict(records=entry['records'], bytes=len(data), sha256=entry['sha256'])
    report['low_range'] = entry['low_range']
    report.update(esp_sha256=hashlib.sha256(output).hexdigest(), esp_bytes=len(output), record_count=manifest['record_count'], deployed=False)
    write_atomic(report_path, (json.dumps(report, indent=1) + '\n').encode())
    print('Thunderdome: three persistent loans, three parking markers, the park bmx, the arrival flea, existing biplane and park board reused')


if __name__ == '__main__':
    main()
