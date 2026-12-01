import hashlib
import json
import struct
from pathlib import Path

from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load
from validate_hotrod_wheel_lighting import validate_shape

ROOT = Path(__file__).resolve().parents[1]
MESH = ROOT / 'mod/meshes/drivables/interceptor'
WORK = ROOT / 'assets/work/interceptor'


def main():
    report = json.loads((WORK/'build_report.json').read_text())
    results = {}
    archive = ROOT/'assets/source/interceptor/source.zip'
    assert hashlib.sha256(archive.read_bytes()).hexdigest() == '80be1b15c312c05eabac42f420be8273e7e9c20071ce2031757869ff604871cc'
    for name in ('interceptor','interceptor_hulk'):
        data = load(MESH/(name+'.nif'))
        blocks = list(data.get_global_iterator())
        shapes = [b for b in blocks if isinstance(b,N.NiTriShape) and b.name != b'RearLampBrakeGlow']
        assert sum(b.data.num_triangles for b in shapes) == 49996
        assert len(shapes) == 9
        wheels = [b for b in shapes if b.name.startswith(b'Wheel')]
        assert {b.name.decode() for b in wheels} == {f'Wheel{p}Tyres' for p in ('FL','FR','RL','RR')}
        textures = sorted({p.decode() for b in blocks if isinstance(b,N.BSShaderTextureSet) for p in b.textures if p})
        for texture in textures:
            assert texture.startswith('textures\\drivables\\interceptor_')
            path = ROOT/'mod'/texture.replace('\\','/')
            assert path.is_file(),texture
            header = path.read_bytes()[:128]
            assert header[:4] == b'DDS ' and header[84:88] in (b'DXT1',b'DXT5')
            assert struct.unpack_from('<I',header,28)[0] > 1
        results[name] = {'triangles':49996,'shapes':len(shapes),'textures':textures,
                         'wheels':{b.name.decode():validate_shape(b) for b in wheels}}
    parked = load(MESH/'interceptor_parkedproxy.nif')
    assert parked.roots[0].collision_object.body.havok_col_filter.layer == 1
    from validate_interceptor_parts import main as validate_parts
    validate_parts()
    results['interceptor_onebody'] = json.loads((WORK/'parts_validation.json').read_text())
    results['passed'] = True
    (WORK/'validation_report.json').write_text(json.dumps(results,indent=2)+'\n')
    print('Interceptor: source hash, 49,996 triangles, legacy/wreck visuals, four outward-lit wheels each, textures, onebody and proxy contracts passed')


if __name__ == '__main__':
    main()
