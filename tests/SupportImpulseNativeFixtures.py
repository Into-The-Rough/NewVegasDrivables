"""Generate solved contact fixtures with isolated PC instructions, never the game."""
import hashlib
import json
from pathlib import Path
import runpy
import struct
import sys

local = Path(__file__).resolve().parents[2] / '_tmp'
exports = Path(sys.argv[1]) if len(sys.argv) > 1 else local / 'support-contact-solver'
output = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[1] / 'build/support_impulse_native_fixtures'
output.mkdir(parents=True, exist_ok=True)
env = runpy.run_path(str(Path(__file__).with_name('SupportContactSolverHarness.py')))
u, put, get, call = (env[key] for key in ('u', 'put', 'get', 'call'))
for block in json.loads((exports / 'export-slices.json').read_text()):
    data = bytes.fromhex(block['hex'])
    assert hashlib.sha256(data).hexdigest() == block['sha256']
    u.mem_write(int(block['address_hex'], 16), data)

body_a, body_b, world, query, atom, instance, acc_a, acc_b, schemas, out, solver, results = (
    env[key] for key in ('body_a', 'body_b', 'world', 'query', 'atom', 'instance',
                         'acc_a', 'acc_b', 'schemas', 'out', 'solver', 'results'))
data_address = 0x20015000
records = []
for reverse in (False, True):
    for points, paired, capacity, stride, limit, seed, iterations in (
            (1, False, 1, 20, 0, 2000, 1), (2, False, 2, 20, 0, 2000, 1),
            (2, True, 2, 20, 0, 2000, 1), (4, True, 4, 20, 0, 2000, 1),
            (1, False, 1, 20, 32, 2000, 1), (1, False, 1, 20, 0, 0, 1),
            (2, True, 8, 28, 0, 2000, 1), (4, True, 4, 20, 0, 2000, 4)):
        for restitution in (0, 4):
            u.mem_write(0x20000000, bytes(0x20000))
            car, ground = (body_b, body_a) if reverse else (body_a, body_b)
            car_acc, fixed_acc = (acc_b, acc_a) if reverse else (acc_a, acc_b)
            sign = -1 if reverse else 1
            for body in (body_a, body_b):
                put(body + 8, 'I', world)
                put(body + 0xAA, 'H', 65535)
            put(car + 0xE8, 'B', 2)
            put(ground + 0xE8, 'B', 5)
            put(instance + 0x0C, 'I', data_address)
            put(instance + 0x14, 'II', body_a, body_b)
            put(data_address, 'I', 0x10CC934)
            put(data_address + 0x28, 'I', atom)
            put(query, 'f', 1 / 60)
            put(query + 0x0C, 'f', 1 / 60)
            put(query + 0x18, 'f', 1)
            put(query + 0x20, 'ff', 60, 1)
            put(query + 0x30, 'II', acc_a, acc_b)
            put(query + 0x60, 'I', instance)
            put(query + 0x70, 'I', 1)
            put(atom + 4, 'HH', points, capacity)
            put(atom + 0x0A, 'B', stride)
            put(atom + 0x12, 'H', 3)
            put(atom + 0x14, 'f', 1)
            props = atom + 0x30 + capacity * 0x20
            for i in range(points):
                put(atom + 0x30 + i * 0x20, '8f', i - (points - 1) / 2, 0, 0, 0, 0, 0, sign, .01)
                put(props + i * stride, 'ff', seed, 0)
                put(props + i * stride + 0x0C, 'BBBB', 32, restitution, limit, 2 if paired and i % 2 else 0)
            put(car_acc + 0x30, '4f', .001, .001, .001, 1 / 1300)
            put(car_acc + 0x10, '4f', 5, 0, -10, 0)
            put(car_acc + 0x20, '4f', 0, 0, 2, 0)
            put(fixed_acc, 'B', 1)
            put(acc_b + 0x80, 'B', 3)
            for acc in (acc_a, acc_b):
                for axis in range(3):
                    put(acc + 0x50 + axis * 16, '4f', *(float(i == axis) for i in range(3)), 0)
            put(out, 'I', schemas)
            call(0xD72190, atom, query, 1, out)
            put(solver, 'f', -1)
            put(solver + 0x40, 'f', 1)
            put(solver + 0x114, 'II', 1, iterations)
            put(solver + 0x120, 'f', 1)
            call(0xD8D030, solver, schemas, acc_a, results)
            velocity = get(car_acc + 0x10, '3f')
            angular = get(car_acc + 0x20, '3f')
            before = bytes(u.mem_read(0x20000000, 0x20000))
            name = f'{len(records):02d}.bin'
            (output / name).write_bytes(before)
            #the native exporter overwrites the stream head after saving the solved values
            call(0xDEF570, solver, results, schemas, acc_a)
            normal = [get(props + i * stride, 'f')[0] for i in range(points)]
            friction = [get(atom + offset, 'f')[0] for offset in (0x18, 0x20, 0x28)]
            records.append(dict(file=name, car=car, points=points, friction_rows=int(seed > 0), normal=normal, friction=friction,
                                linear=[(velocity[i] - (5, 0, -10)[i]) * 1300 for i in range(3)],
                                angular=[(angular[i] - (0, 0, 2)[i]) / .001 for i in range(3)]))

(output / 'expected.json').write_text(json.dumps(records, indent=2))
with (output / 'expected.txt').open('w') as stream:
    for row in records:
        numbers = [row['car'], row['points'], row['friction_rows'], *row['linear'], *row['angular'],
                   *row['normal'], *row['friction']]
        stream.write(row['file'] + ' ' + ' '.join(str(x) for x in numbers) + '\n')
print(f'PASS {len(records)} native solved/exported contact fixtures: {output}')
if len(sys.argv) < 3:
    shipped = local / 'support-impulse-fixtures'
    for path in sorted(shipped.iterdir()):
        assert (output / path.name).read_bytes() == path.read_bytes(), path.name
    print(f'PASS regenerated fixtures match {shipped}')
