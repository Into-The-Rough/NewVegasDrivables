"""Check the engine's ordered notes in the actual creature clips."""
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
from build_hap_horse_creature_test import read_nif, text_keys_for

for group, hit, chain in ((b"AttackLeft", 14, b"a:R"), (b"AttackRight", 16, b"a:L"), (b"AttackPower", 33, None)):
    name = group.decode().lower() + ".kf"
    seq = read_nif(root / "mod/meshes/drivables/hap_horse" / name).roots[0]
    assert seq.name == group and seq.cycle_type == 2
    notes = [(key.time, key.value) for key in seq.text_keys.text_keys]
    expected = [(seq.start_time, b"start"), *text_keys_for(name), (seq.stop_time, b"end")]
    assert len(notes) == len(expected)
    assert all(abs(a - b) < 1e-6 and x == y for (a, x), (b, y) in zip(notes, expected))
    timing = [(t, key) for t, key in notes if not key.startswith(b"Blend")]
    assert [key for t, key in timing] == [b"start", b"hit", *([chain] if chain else []), b"end"], name
    assert all(a[0] < b[0] for a, b in zip(timing, timing[1:]))
    assert abs(timing[1][0] * 30 - hit) < 0.001
print("PASS horse attack groups, hit frames, chain markers and end slots")
