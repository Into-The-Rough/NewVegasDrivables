"""Replay isolated PC Havok instructions in Unicorn. Never starts FalloutNV.exe.

Pass the local IDA byte-export directory described in SUPPORT_CONTACT_ADMISSION.md.
The fixture is a single contact and solver iteration, not a driving simulation.
"""
import hashlib
import json
from pathlib import Path
import struct
import sys

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW


u = Uc(UC_ARCH_X86, UC_MODE_32)
u.mem_map(0x400000, 0xF00000)
for name in ('native-slices.json', 'extra-slices.json', 'crt-slices.json', 'table-slices.json'):
    for block in json.loads((Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / '_tmp/support-contact-solver') / name).read_text()):
        data = bytes.fromhex(block['hex'])
        assert hashlib.sha256(data).hexdigest() == block['sha256']
        u.mem_write(int(block['address_hex'], 16), data)
u.mem_map(0x20000000, 0x100000)
u.mem_map(0x21000000, 0x100000)


def put(address, fmt, *values):
    u.mem_write(address, struct.pack('<' + fmt, *values))


def get(address, fmt):
    return struct.unpack('<' + fmt, u.mem_read(address, struct.calcsize('<' + fmt)))


def call(address, *args, this=0):
    stack, stop = 0x210FF000, 0x200FF000
    put(stack, 'I' * (len(args) + 1), stop, *args)
    u.reg_write(UC_X86_REG_ESP, stack)
    u.reg_write(UC_X86_REG_ECX, this)
    u.reg_write(UC_X86_REG_FPCW, 0x27F)
    u.emu_start(address, stop, count=100000)
    assert u.reg_read(UC_X86_REG_EIP) == stop


body_a, body_b, world, query, atom, instance, internal, acc_a, _, schemas, out, simulation, settings = (
    0x20000000 + i * 0x1000 for i in range(13))
acc_b, solver, results, manager = acc_a + 0x80, 0x20010000, 0x20012000, 0x20014000
props = atom + 0x50
#isolated startup state: flying-colours check complete, crt default mode, native basis vectors
put(0x1269204, 'B', 1)
put(0x126FD90, 'I', 1)
for axis in range(4):
    put(0x1268370 + axis * 16, '4f', *(float(i == axis) for i in range(4)))

#0xcfd800 combines the actual car/deck materials, including compression
put(manager + 0x3C, 'I', atom)
put(manager + 0x58, 'II', body_a, body_b)
for body, friction, restitution in ((body_a, .15, .04), (body_b, .85, .03)):
    put(body + 0x20, 'b', -16)
    put(body + 0x90, 'ff', friction, restitution)
call(0xCFD800, body_a + 0x10, body_b + 0x10, 10000, props, this=manager)
friction_byte, restitution_byte = get(props + 0x0C, 'BB')
assert (friction_byte, restitution_byte) == (32, 4)
assert abs(get(0x10C7948 + 4 * friction_byte, 'f')[0] - .368) < 1e-6

rows = {}
for restitution in (0, restitution_byte):
    for gap in (0, .85):
        u.mem_write(0x20000000, b'\0' * 0x10000)
        for body in (body_a, body_b):
            put(body + 8, 'I', world)
        put(body_a + 0x1AC, 'f', 1 / 1300)
        put(body_a + 0x1B0, '4f', 5, 0, -10, 0)
        put(world + 0x78, 'I', simulation)
        put(simulation + 0x68, 'I', settings)
        put(settings + 0x70, 'f', 1)
        put(query, 'f', 1 / 60)
        put(query + 0x0C, 'f', 1 / 60)
        put(query + 0x18, 'f', 1)
        put(query + 0x20, 'ff', 60, 1)
        put(query + 0x30, 'II', acc_a, acc_b)
        put(query + 0x60, 'I', instance)
        put(query + 0x70, 'I', 1)
        put(instance + 0x14, 'II', body_a, body_b)
        put(instance + 0x30, 'I', internal)
        put(atom + 4, 'HH', 1, 1)
        put(atom + 0x0A, 'B', 20)
        put(atom + 0x30, '8f', 0, 0, 0, 0, 0, 0, 1, gap)
        put(props + 0x0C, 'BB', friction_byte, restitution)
        put(props + 0x0F, 'B', 1)
        put(acc_a + 0x30, '4f', 0, 0, 0, 1 / 1300)
        put(acc_a + 0x10, '4f', 5, 0, -10, 0)
        put(acc_b, 'B', 1)
        put(acc_b + 0x80, 'B', 3)
        for acc in (acc_a, acc_b):
            for axis in range(3):
                put(acc + 0x50 + axis * 16, '4f', *(float(i == axis) for i in range(3)), 0)
        call(0xD92900, 0x2000E000, query, atom, 2)
        seed, bounce = get(props, 'ff')
        bias = get(props + 0x10, 'f')[0]
        put(out, 'I', schemas)
        call(0xD72190, atom, query, 1, out)
        target = get(schemas + 0x1C, 'f')[0]
        friction_limit = get(schemas + 0xA4, 'f')[0]
        u.mem_write(solver, b'\0' * 0x2000)
        u.mem_write(results, b'\0' * 0x100)
        put(solver, 'f', -1)
        put(solver + 0x40, 'f', 1)
        put(solver + 0x114, 'II', 1, 1)
        put(solver + 0x120, 'f', 1)
        call(0xD8D030, solver, schemas, acc_a, results)
        row = dict(restitution_byte=restitution, gap=gap, seed=seed, bounce=bounce,
                   bias=bias, target=target, friction_limit=friction_limit,
                   impulses=get(results, '4f'), velocity=get(acc_a + 0x10, '3f'))
        rows[restitution, gap] = row
        print(json.dumps(row))

plain, bouncing = rows[0, .85], rows[4, .85]
assert .85 > 10 / 60
assert plain['impulses'][0] == 0 and plain['impulses'][1] < -900
assert plain['velocity'][2] == -10 and plain['velocity'][0] < 4.3
assert bouncing['bias'] > .85 and bouncing['impulses'][0] > 10000
assert bouncing['velocity'][2] > -2.2 and bouncing['velocity'][0] < 4.3
assert rows[0, 0]['impulses'][0] > 12000
assert rows[4, 0]['velocity'][2] > 0
print('PASS native materials, first-contact setup, Jacobian and solver; no game process')
