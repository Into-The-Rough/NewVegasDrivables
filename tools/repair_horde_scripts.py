"""Keep Horde death scripts instead of inheriting the vanilla template's script."""
import hashlib
import json
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
USE_SCRIPT = 1 << 9


def own_script(data):
    #xedit fnv CREA ACBS: the final uint16 is template flags, bit 9 is use script
    if len(data) != 24:
        raise ValueError('unexpected creature ACBS size')
    result = bytearray(data)
    flags, = struct.unpack_from('<H', result, 22)
    struct.pack_into('<H', result, 22, flags & ~USE_SCRIPT)
    return bytes(result)


def repair(raw, offset=0):
    out = bytearray(raw)
    found = set()
    def walk(start, end):
        pos = start
        while pos < end:
            size, = struct.unpack_from('<I', out, pos+4)
            sig = out[pos:pos+4]
            if sig == b'GRUP':
                walk(pos+24, pos+size)
                pos += size
                continue
            flags, fid = struct.unpack_from('<II', out, pos+8)
            if sig == b'CREA' and 0x01000910+offset <= fid <= 0x01000915+offset:
                assert not flags & 0x40000
                fields = {}
                sub = pos+24
                while sub < pos+24+size:
                    tag = bytes(out[sub:sub+4])
                    length, = struct.unpack_from('<H', out, sub+4)
                    assert tag != b'XXXX'
                    fields[tag] = bytes(out[sub+6:sub+6+length])
                    if tag == b'ACBS':
                        out[sub+6:sub+6+length] = own_script(fields[tag])
                    sub += 6+length
                assert sub == pos+24+size
                assert fields[b'SCRI'] == struct.pack('<I', 0x0100090E+offset)
                assert b'ACBS' in fields and fid not in found
                found.add(fid)
            pos += 24+size
        assert pos == end
    walk(0, len(out))
    assert len(found) == 6
    return bytes(out)


def main():
    from make_esp import build_esp, update_metadata, write_atomic, DEFAULT_MANIFEST, DEFAULT_DIST
    source = ROOT/'content/drivein-horde/MojaveHorde.esm'
    blob = ROOT/'dist/world_blobs/mojave_horde_CREA.bin'
    for path, offset in [(source, 0), (blob, 0x300000)]:
        write_atomic(path, repair(path.read_bytes(), offset))
    source_hash = hashlib.sha256(source.read_bytes()).hexdigest()
    blob_hash = hashlib.sha256(blob.read_bytes()).hexdigest()
    report_path = source.parent/'build_report.json'
    report = json.loads(report_path.read_text())
    report['plugin_sha256'] = source_hash
    report_path.write_text(json.dumps(report, indent=2)+'\n')
    report_path = ROOT/'dist/world_blobs/mojave_horde.json'
    report = json.loads(report_path.read_text())
    report['source_sha256'] = source_hash
    report['blobs']['CREA']['sha256'] = blob_hash
    report_path.write_text(json.dumps(report, indent=1)+'\n')
    manifest = json.loads(DEFAULT_MANIFEST.read_text())
    for group in manifest['groups']:
        for entry in group.get('blobs', []):
            if entry['path'] == blob.relative_to(ROOT).as_posix():
                entry['sha256'] = blob_hash
    update_metadata(manifest)
    write_atomic(DEFAULT_DIST, build_esp(manifest))
    DEFAULT_MANIFEST.write_text(json.dumps(manifest, indent='\t')+'\n')


if __name__ == '__main__':
    main()
