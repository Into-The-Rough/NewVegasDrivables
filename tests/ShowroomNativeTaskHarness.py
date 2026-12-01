"""Emulate isolated task completion/refcount routines, without launching New Vegas."""
from pathlib import Path
import struct
import json

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_ESP

fixture = Path('/mnt/d/plugins/_tmp/showroom-native-task.json')
blocks = json.loads(fixture.read_text())['functions']


def image_bytes(address, length):
    code = bytes.fromhex(blocks[hex(address)])
    assert len(code) == length, f'IDA fixture size changed for {address:#x}'
    return code


machine = Uc(UC_ARCH_X86, UC_MODE_32)
pages = set()


def memory(address, content):
    for page in range(address & ~0xFFF, (address + len(content) + 0xFFF) & ~0xFFF, 0x1000):
        if page not in pages:
            machine.mem_map(page, 0x1000)
            pages.add(page)
    machine.mem_write(address, content)


def write(address, value):
    memory(address, struct.pack('<I', value))


def read(address):
    return struct.unpack('<I', machine.mem_read(address, 4))[0]


finish, drop, model_drop, decrement = 0xC3FCA0, 0x44DD60, 0x40C130, 0x4019A0
for address, size in ((finish, 0x3A), (drop, 0x51), (model_drop, 0x1A), (decrement, 0xF)):
    memory(address, image_bytes(address, size))

task, vtable, manager, model = 0x3000000, 0x3001000, 0x3002000, 0x3003000
finish_callback, remove_callback, destroy_callback, atomic_callback, stop = range(0x3100000, 0x3105000, 0x1000)
memory(task, bytes(0x48))
memory(model, bytes(0x10))
memory(manager, bytes(4))
memory(finish_callback, b'\xC3')
memory(remove_callback, b'\xC2\x04\x00')
memory(destroy_callback, b'\xC2\x04\x00')
memory(atomic_callback, b'\xC2\x04\x00')
memory(stop, b'\x90')
memory(0x44E050, b'\xE9' + struct.pack('<i', remove_callback - 0x44E055))
write(0xFDF1C4, atomic_callback)
write(task, vtable)
write(vtable, destroy_callback)
write(vtable + 8, finish_callback)
write(task + 8, 3)
write(task + 0xC, 3)
write(model + 4, 1)
write(model + 8, 9)
events = []


def hook(uc, address, size, user):
    if address == finish_callback:
        assert uc.reg_read(UC_X86_REG_ECX) == task and read(task + 0xC) == 4
        write(task + 0x30, model)
        events.append('finish')
    elif address == remove_callback:
        assert uc.reg_read(UC_X86_REG_ECX) == manager and read(task + 0xC) == 5
        assert read(task + 0x30) == model
        write(task + 8, read(task + 8) - 1)
        events.append('map removal')
    elif address == atomic_callback:
        pointer = read(uc.reg_read(UC_X86_REG_ESP) + 4)
        value = read(pointer) - 1
        write(pointer, value)
        uc.reg_write(UC_X86_REG_EAX, value)
    elif address == destroy_callback:
        assert uc.reg_read(UC_X86_REG_ECX) == task and read(task + 8) == 0
        assert read(uc.reg_read(UC_X86_REG_ESP) + 4) == 1
        events.append('destroy')


machine.hook_add(UC_HOOK_CODE, hook)


def call(address, this, arguments=()):
    stack = 0x4000800
    memory(0x4000000, bytes(0x1000))
    memory(stack, struct.pack('<' + 'I' * (1 + len(arguments)), stop, *arguments))
    machine.reg_write(UC_X86_REG_ESP, stack)
    machine.reg_write(UC_X86_REG_ECX, this)
    machine.emu_start(address, stop, count=1000)
    return machine.reg_read(UC_X86_REG_ESP) - stack


assert call(finish, manager, (task,)) == 8
assert events == ['finish', 'map removal'] and read(task + 8) == 2
assert call(drop, task) == 4
assert read(task + 8) == 1 and 'destroy' not in events
assert call(model_drop, model) == 4
assert read(model + 4) == 0 and read(model + 8) == 9
assert call(drop, task) == 4
assert events[-1] == 'destroy'
print('PASS native task Finish publication, thiscall stack cleanup, retained output lifetime and distinct Model/task counters')
