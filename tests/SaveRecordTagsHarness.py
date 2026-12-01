#!/usr/bin/env python3
"""check co-save record tags: one writer module per tag, and no load branch hidden by an earlier unguarded one."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
#same record format, same loader: SaveCombatSurrogates appends SpawnRetirement's doomed surrogates as a second record
shared = {'DRCT': {'SpawnRetirement', 'VehicleCombat'}}


def sources():
    for path in [root / 'Drivables.cpp', *sorted((root / 'drivables').glob('*'))]:
        if path.suffix in ('.cpp', '.h', '.inl'):
            yield path


def writers():
    tags = {}
    for path in sources():
        text = path.read_text(errors='replace')
        found = re.findall(r"OpenRecord\('([A-Za-z]{4})'", text)
        found += re.findall(r"constexpr\s+\w+(?:::\w+)?\s+k\w*RecordType\w*\s*=\s*'([A-Za-z]{4})'", text)
        for tag in found: tags.setdefault(tag, set()).add(path.stem)
    return tags


def hidden_branches(text):
    #a repeated tag is reachable only if every earlier branch for it carries a guard
    errors = []
    for loop in re.finditer(r'while \(ser->GetNextRecordInfo\(&type, &version, &length\)\) \{', text):
        depth, end = 1, loop.end()
        while depth:
            depth += {'{': 1, '}': -1}.get(text[end], 0)
            end += 1
        hits = [(m.group(1), bool(m.group(2))) for m in
            re.finditer(r"type == '([A-Za-z]{4})'(\s*&&)?", text[loop.end():end])]
        for i, (tag, guarded) in enumerate(hits):
            if not guarded and any(t == tag for t, _ in hits[i + 1:]):
                errors.append(tag)
    return errors


def main():
    tags = writers()
    for tag, modules in tags.items():
        assert len(modules) == 1 or shared.get(tag) == modules, f'{tag} written by {sorted(modules)}'
    assert tags['HCRS'] == {'HorseFalls'} and tags['HDRP'] == {'HorseDroppings'}

    dispatch = (root / 'Drivables.cpp').read_text(errors='replace')
    assert not hidden_branches(dispatch), f'unreachable load branch for {hidden_branches(dispatch)}'
    assert "type == 'HCRS' && !HorseFalls::IsCrashRecord(version, length)" in dispatch

    #pre-'HDRP' saves carry droppings under 'HCRS', so the falls record's size must never be a droppings size
    falls = (root / 'drivables/HorseFalls.cpp').read_text()
    droppings = (root / 'drivables/HorseDroppings.cpp').read_text()
    crash = 4 * int(re.search(r'kCrashSlots = (\d+)', falls).group(1))
    row = int(re.search(r'length % (\d+)', droppings).group(1))
    slots = int(re.search(r'kSlots = (\d+)', droppings).group(1))
    assert all(crash != row * n for n in range(slots + 1)), 'falls record size collides with droppings'
    print(f'PASS: {len(tags)} record tags, single writers, reachable load branches, legacy HCRS routing')


if __name__ == '__main__':
    main()
