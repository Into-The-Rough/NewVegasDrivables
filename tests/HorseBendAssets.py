"""Verify all private gait sources retain native tracks and synchronization contracts."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from horse_motion_private_sources import FILES, GAITS
from validate_hap_rider_kf import load_nif
from validate_rider_weapon_tracks import exact

for private, original in FILES:
    actual = load_nif(ROOT / 'mod' / private)
    source = load_nif(ROOT / 'mod' / original)
    a, b = actual.roots[0], source.roots[0]
    assert a.cycle_type == 0 and a.start_time == 0 and a.frequency == 1
    keys = [(key.time, bytes(key.value)) for key in a.text_keys.text_keys]
    assert [(time, value) for time, value in keys if value.startswith(b'm:')] == [
        (0, b'm:stride'), (a.stop_time / 2, b'm:stride_half')], private
    assert [key for key in keys if not key[1].startswith(b'm:')] == [
        (key.time, bytes(key.value)) for key in b.text_keys.text_keys if not bytes(key.value).startswith(b'm:')], private
    for field in ('name', 'start_time', 'stop_time', 'frequency', 'cycle_type', 'num_controlled_blocks'):
        assert getattr(a, field) == getattr(b, field), (private, field)
    for block, old in zip(a.controlled_blocks, b.controlled_blocks):
        assert block.get_node_name() == old.get_node_name() and block.priority == old.priority
        assert exact(block.interpolator, actual) == exact(old.interpolator, source), (private, block.get_node_name())
for gait, clips in GAITS:
    durations = []
    for clip, side in zip(clips, ('', 'Left', 'Right')):
        for path in (f'horse/{clip}.kf', f'rider/SpecialIdle_DrvHorse_Rider_{gait}{side}.kf'):
            durations.append(load_nif(ROOT / 'mod/meshes/drivables/horse_motion' / path).roots[0].stop_time)
    assert max(durations) - min(durations) < .00002, (gait, durations)
print('30 private gait assets: native tracks, event keys, phase markers and paired cycle lengths passed')
