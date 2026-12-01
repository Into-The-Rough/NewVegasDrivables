"""Emulate isolated PC geometry routines, never launch or enter the game loop."""
from pathlib import Path
import struct
import sys

import json
import hashlib
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

exports = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / '_specs/DrivablesNVSE/horde-sink-20261101/native-geometry.json'
u = Uc(UC_ARCH_X86, UC_MODE_32)
u.mem_map(0x400000, 0x1000000)
for block in json.loads(exports.read_text()):
    code = bytes.fromhex(block['hex'])
    assert hashlib.sha256(code).hexdigest() == block['sha256']
    u.mem_write(int(block['address_hex'], 16), code)
scratch = 0x20000000
u.mem_map(scratch, 0x800000)
stack, stop, pack = scratch + 0x700000, scratch + 0x710000, scratch + 0x710100
data, vertices, normals, uv, triangles = (scratch + offset for offset in (0, 0x1000, 0x10000, 0x40000, 0x50000))
buffer, shader, table, renderer, chips, chip = (scratch + offset for offset in (0x60000, 0x61000, 0x62000, 0x63000, 0x64000, 0x65000))


def put(address, fmt, *values):
    u.mem_write(address, struct.pack('<' + fmt, *values))


def get(address, fmt):
    return struct.unpack('<' + fmt, bytes(u.mem_read(address, struct.calcsize('<' + fmt))))


def call(address, this, *args):
    put(stack, 'I' * (len(args) + 1), stop, *args)
    u.reg_write(UC_X86_REG_ESP, stack)
    u.reg_write(UC_X86_REG_ECX, this)
    u.emu_start(address, stop, count=200000)
    assert u.reg_read(UC_X86_REG_EIP) == stop, hex(address)
    assert u.reg_read(UC_X86_REG_ESP) == stack + 4 * (len(args) + 1), hex(address)
    return u.reg_read(UC_X86_REG_EAX)


packed = []
# Stand-in for kernel32 InterlockedIncrement, the only OS import in these routines.
interlocked = scratch + 0x710300
put(get(0xA5D3B5 + 2, 'I')[0], 'I', interlocked)
u.mem_write(interlocked, bytes.fromhex('8b442404ff008b00c20400'))


def stub(machine, address, size, _):
    if address == 0xA7EE30:
        # Bounds are replaced by SpriteBatch::End; keep the native constructor's ABI.
        sp = machine.reg_read(UC_X86_REG_ESP)
        return_to, count, pointer = get(sp, 'III')
        assert count == 32 and pointer == vertices
        machine.reg_write(UC_X86_REG_ESP, sp + 12)
        machine.reg_write(UC_X86_REG_EIP, return_to)
    elif address == pack:
        sp = machine.reg_read(UC_X86_REG_ESP)
        args = get(sp + 4, '9I')
        assert args[0] == data and args[1:3] == (0, 0)
        packed.append(get(data + 0x58, 'H')[0])
        machine.reg_write(UC_X86_REG_EAX, 1)
        machine.reg_write(UC_X86_REG_ESP, sp + 40)
        machine.reg_write(UC_X86_REG_EIP, get(sp, 'I')[0])


u.hook_add(UC_HOOK_CODE, stub)
call(0xFB5DC0, 0)
assert call(0xA816A0, data, 32, vertices, normals, 0, uv, 1, 0x1000, 16, triangles, 32, 16) == data
assert get(data, 'I')[0] == 0x109E32C
assert get(data + 8, 'H')[0] == 32
assert get(data + 0x40, 'H')[0] == 16
assert get(data + 0x44, 'I')[0] == 48
assert get(data + 0x20, 'IIII') == (vertices, normals, 0, uv)
assert get(data + 0x48, 'I')[0] == triangles
put(data + 0x34, 'I', buffer)
put(buffer + 0x20, 'I', 1)
put(buffer + 0x28, 'I', chips)
put(chips, 'I', chip)
put(chip + 8, 'I', 1)
put(shader, 'I', table)
put(shader + 0x20, 'I', 1)
put(table + 0xAC, 'I', pack)
for quads in (8, 1, 7, 0, 8):
    call(0xA81810, data, quads * 4)
    call(0xA81820, data, quads * 2)
    assert call(0xA81710, data) & 0xFFFF == quads * 4
    assert call(0xA81720, data) & 0xFFFF == quads * 2
    assert get(data + 8, 'H')[0] == 32 and get(data + 0x40, 'H')[0] == 16
    put(data + 0x0E, 'H', 0x0B)
    assert call(0xE71FE0, renderer, buffer, data, 0, shader, 0) & 0xFF == 1
    assert get(buffer + 0x18, 'II') == (quads * 4, 32)
    assert get(buffer + 0x40, 'II') == (quads * 2, 16)
assert packed == [32, 4, 28, 0, 32]

# Feed the native stream selector a recording conversion callback.
selector, outputs, converter, callback, entry = (scratch + offset for offset in (0x66000, 0x67000, 0x68000, 0x69000, 0x6A000))
convert = scratch + 0x710200
put(0x126F550, 'I', selector)
put(selector + 4, 'I', outputs)
put(outputs + 2 * 4, 'I', converter)
put(converter + 8, 'I', callback)
put(callback + 3 * 4, 'I', convert)
put(0x126F508 + 2 * 4, 'I', 12)
selected = []


def record(machine, address, size, _):
    if address != convert:
        return
    sp = machine.reg_read(UC_X86_REG_ESP)
    descriptor = get(sp + 4, 'I')[0]
    selected.append((get(descriptor + 8, 'H')[0], get(descriptor + 0x10, 'I')[0]))
    machine.reg_write(UC_X86_REG_EAX, 1)
    machine.reg_write(UC_X86_REG_ESP, sp + 4)
    machine.reg_write(UC_X86_REG_EIP, get(sp, 'I')[0])


u.hook_add(UC_HOOK_CODE, record)
for semantic in (0, 3, 13, 14):
    put(entry + 8, 'II', semantic, 2)
    assert call(0xE7A200, 0, 4, data, 0, 0, entry, 12, scratch + 0x6B000, 0, 0) == 1
assert selected == [(4, vertices), (4, normals), (4, normals + 32 * 24), (4, normals + 32 * 12)]
print('native sprite geometry: ctor ABI, setters, renderer active/capacity counts and tangent/binormal strides passed')
