"""Read a developer heap capture without loading or executing game code."""

import argparse
import json
from pathlib import Path, PureWindowsPath
import re
import struct

EVENT = struct.Struct("<QII6I")
ALLOCATION_BYTES = 96
RECENT_BYTES = 56
WINDOW_BYTES = 4168


def analyze(path, extra_addresses=()):
    data = path.read_bytes()
    if len(data) < 72:
        raise ValueError("Truncated capture header")
    header = struct.unpack_from("<18I", data)
    magic, version, header_bytes, record_bytes, sets, recent_count = header[:6]
    if magic != 0x48565044 or version != 1:
        raise ValueError("Unsupported heap capture")
    expected_header = 72 + 128 + 2 * WINDOW_BYTES
    expected_records = sets * 4 * ALLOCATION_BYTES + recent_count * RECENT_BYTES + 48
    if header_bytes != expected_header or record_bytes != expected_records or len(data) != header_bytes + record_bytes:
        raise ValueError("Truncated capture or incompatible record layout")
    pid, tick, heap, block, preceding, base, extent, alloc_hook, free_hook, alloc_slot, free_slot, skipped = header[6:]
    modules = []
    report = path.with_suffix(".txt")
    if report.exists():
        for line in report.read_text(errors="replace").splitlines():
            match = re.fullmatch(r"module ([0-9A-F]+) ([0-9A-F]+) (.+)", line)
            if match:
                modules.append((int(match[1], 16), int(match[2], 16), match[3]))

    def location(address):
        for start, size, name in modules:
            if start <= address < start + size:
                return f"{PureWindowsPath(name).name}+0x{address-start:X} (0x{address:08X})"
        return f"0x{address:08X} (module unknown)"

    def event(offset):
        sequence, when, thread, *stack = EVENT.unpack_from(data, offset)
        return {"sequence": sequence, "tick": when, "thread": thread,
                "stack": [location(address) for address in stack if address]}

    addresses = set(extra_addresses)
    addresses.update(address + 8 for address in (block, preceding) if address)
    allocations = []
    for offset in range(header_bytes, header_bytes + sets * 4 * ALLOCATION_BYTES, ALLOCATION_BYTES):
        owner, address, size, state = struct.unpack_from("<4I", data, offset)
        if owner == heap and address in addresses:
            allocations.append({"payload": f"0x{address:08X}", "requested_size": size,
                                "state": "allocated" if state == 1 else "free attempted",
                                "allocated": event(offset + 16), "latest_free_attempt": event(offset + 56)})
    recent_offset = header_bytes + sets * 4 * ALLOCATION_BYTES
    recent = []
    kinds = {1: "allocated", 2: "free attempt", 3: "repeated free attempt", 4: "allocation replaced live record"}
    for offset in range(recent_offset, recent_offset + recent_count * RECENT_BYTES, RECENT_BYTES):
        owner, address, size, operation = struct.unpack_from("<4I", data, offset)
        if owner == heap and address in addresses:
            recent.append({"payload": f"0x{address:08X}", "requested_size": size,
                           "operation": kinds.get(operation, "unknown"), **event(offset + 16)})
    counters = struct.unpack_from("<6Q", data, recent_offset + recent_count * RECENT_BYTES)
    windows = []
    for offset in (200, 200 + WINDOW_BYTES):
        start, length = struct.unpack_from("<2I", data, offset)
        if length > 4096:
            raise ValueError("Invalid memory window length")
        chunks = []
        for at in range(0, length, 64):
            readable = data[offset + 8 + at // 64] != 0
            payload = data[offset + 72 + at:offset + 72 + min(at + 64, length)]
            chunks.append({"address": f"0x{start+at:08X}", "readable": readable,
                           "hex": payload.hex() if readable else None})
        windows.append({"start": f"0x{start:08X}", "bytes": length, "chunks": chunks})
    return {"pid": pid, "tick": tick, "heap": f"0x{heap:08X}", "damaged_header": f"0x{block:08X}",
            "forward_predecessor": f"0x{preceding:08X}",
            "reason": data[72:200].split(b"\0", 1)[0].decode(errors="replace"),
            "coverage": dict(zip(("events", "evictions", "live_evictions", "unknown_frees", "repeated_frees", "live_replacements"), counters),
                             recursive_skips=skipped, allocation_hook_installed=alloc_hook, free_hook_installed=free_hook,
                             current_slots=[f"0x{alloc_slot:08X}", f"0x{free_slot:08X}"], module_table_available=bool(modules)),
            "limitations": ["The detected block and its neighbours are leads, not proof of the writer.",
                            "Histories are bounded; missing records and sequence zero mean unknown origin.",
                            "Free events are attempts before the engine call, not proof of successful deallocation.",
                            "Unobserved calls or reuse can mimic repeated frees. Stacks may be partial.",
                            "Memory windows are captured under the heap lock, not a complete process snapshot."],
            "allocations": allocations, "recent_events": sorted(recent, key=lambda item: item["sequence"]),
            "windows": windows}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--address", action="append", type=lambda value: int(value, 0), default=[], help="additional payload address")
    args = parser.parse_args()
    print(json.dumps(analyze(args.capture, args.address), indent=2))
