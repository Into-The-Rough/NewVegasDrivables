"""Run isolated PC list-removal instructions in Unicorn; never launch FalloutNV.exe."""
import hashlib
import json
from pathlib import Path
import struct
import sys

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_EBP

EXPORT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / '_tmp/retirement-script-cleanup/functions.json'
BLOCKS = [{"address_hex":"0x545590","size":46,"sha256":"7f543f7a4aaf26c9f1313bb935e5419e5cb59e5cfe9685b543702204931c51b4"},{"address_hex":"0x905330","size":273,"sha256":"4fb2a29a9a3ef1b0c44299374bc4e9e14d3ceba52cb0e489b6915b416099bc3b"},{"address_hex":"0x8256d0","size":49,"sha256":"415ebc04f1da7d439ad21a4457b3223423613e020c486787f7e246699565c525"},{"address_hex":"0x4702f0","size":44,"sha256":"808f3ffe6c47d9380068c4755f71559817c5de4cdb438095367e4812506fa2c6"},{"address_hex":"0x46ffb0","size":19,"sha256":"03797c33351b6b965eb40e42022b4681ee811fc403b049e153d7822f9011603c"},{"address_hex":"0x470470","size":110,"sha256":"e8d38c57be324f92cdd7ca60d9483d326117e081286425e77eb6d98160123709"}]

code_by_address = {block['address_hex']: bytes.fromhex(block['hex']) for block in json.loads(EXPORT.read_text())}
u = Uc(UC_ARCH_X86, UC_MODE_32)
pages = set()
for block in BLOCKS:
    address = int(block['address_hex'], 16)
    code = code_by_address[block['address_hex']]
    assert len(code) == block['size']
    assert hashlib.sha256(code).hexdigest() == block['sha256'], block
    for page in range(address & ~0xFFF, (address + len(code) + 0xFFF) & ~0xFFF, 0x1000):
        if page not in pages:
            u.mem_map(page, 0x1000)
            pages.add(page)
    u.mem_write(address, code)

CELL, DATA, NODES, STACK, STOP, FREE = 0x20000000, 0x20001000, 0x20010000, 0x30008000, 0x40000000, 0x401030
u.mem_map(CELL, 0x20000)
u.mem_map(0x30000000, 0x10000)
u.mem_map(STOP, 0x1000)
u.mem_map(FREE & ~0xFFF, 0x1000)
u.mem_write(FREE, b'\xC3')
freed = []

def put(address, *values):
    u.mem_write(address, struct.pack('<' + 'I' * len(values), *values))

def get(address):
    return struct.unpack('<I', u.mem_read(address, 4))[0]

def free_hook(emu, address, size, data):
    if address == FREE:
        pointer = get(emu.reg_read(UC_X86_REG_ESP) + 4)
        assert pointer >= NODES and pointer not in freed
        assert get(pointer + 4) == 0
        freed.append(pointer)

u.hook_add(UC_HOOK_CODE, free_hook, begin=FREE, end=FREE)

def make(entries, loaded=True):
    u.mem_write(CELL, bytes(0x20000))
    put(CELL + 0xC4, DATA if loaded else 0)
    freed.clear()
    nodes = [DATA + 0x4C] + [NODES + i * 8 for i in range(max(0, len(entries) - 1))]
    for i, item in enumerate(entries):
        put(nodes[i], item, nodes[i + 1] if i + 1 < len(entries) else 0)

def remaining():
    out, seen, node = [], set(), DATA + 0x4C
    while node:
        assert node not in seen and node not in freed
        seen.add(node)
        item = get(node)
        if item:
            out.append(item)
        node = get(node + 4)
    return out

def remove(item):
    put(STACK, STOP, item)
    u.reg_write(UC_X86_REG_ECX, CELL)
    u.reg_write(UC_X86_REG_ESP, STACK)
    u.reg_write(UC_X86_REG_EBP, 0xABCD0000)
    u.emu_start(0x545590, STOP, count=20000)
    assert u.reg_read(UC_X86_REG_ESP) == STACK + 8
    assert u.reg_read(UC_X86_REG_EBP) == 0xABCD0000

A, B, C = 0x21000100, 0x21000200, 0x21000300
cases = [([], A), ([A], A), ([A, B, C], A), ([A, B, C], B), ([A, B, C], C),
         ([A, B], C), ([A, A, B], A), ([0, A, B], A), ([A, 0, B], B), ([A], 0)]
for entries, item in cases:
    make(entries)
    expected = entries.copy()
    if item and item in expected:
        expected.remove(item)
    remove(item)
    assert remaining() == [x for x in expected if x], (entries, item, remaining())

make([A, A, B, A, C, A])
for count in range(4):
    remove(A)
    assert remaining().count(A) == 3 - count
assert remaining() == [B, C] and len(freed) == 4
make([A], loaded=False)
remove(A)
assert remaining() == [A] and not freed
print('native script-list removal: exact PC bytes, thiscall/ret 4, empty/head/middle/tail/duplicates/null entries and missing render data passed')
