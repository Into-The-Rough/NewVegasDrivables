"""A gear block that came back from a save belongs to no live slot: the reconciler collects every profile's gear form, one-body aircraft included, and deletes any gear ref PlaneGearCollision does not own."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
parked = (root / 'drivables/ParkedVehicles.cpp').read_text()
gear = (root / 'drivables/PlaneGearCollision.cpp').read_text()


def braced(text, marker):
    start = text.index(marker)
    begin = text.index('{', start)
    depth, end = 1, begin + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


def flat(text):
    return re.sub(r'\s+', '', text)


reconcile = flat(braced(parked, 'void ParkedHullReconcile()'))
collect = reconcile.index('if(entry.cfg.gearCollisionLow)gearForms.insert(')
assert collect < reconcile.index('if(entry.cfg.oneBody)continue;'), 'gear forms are collected before one-body profiles are skipped'
assert 'if(proxyForms.empty()&&gearForms.empty())return;' in reconcile, 'a load order with only aircraft still sweeps'
scan = reconcile.index('if(gearForms.count(r->baseForm->refID)){')
assert 'if(!PlaneGearCollision::Owns(r->refID))orphans.push_back(' in reconcile[scan:], 'only unowned gear refs are orphans'
assert reconcile.index('continue;', scan) < reconcile.index('if(!proxyForms.count(r->baseForm->refID))continue;', scan), \
    'a gear ref never falls through to the driving-proxy ownership test'
assert '||PlaneGearCollision::Owns(orphan.refID))continue;' in reconcile, 'a gear block a slot took since the scan is kept'

owns = flat(braced(gear, 'bool Owns(UInt32 refID)'))
assert owns == flat('bool Owns(UInt32 refID){if (!refID) return false;for (auto& slot : s_slots) if (slot.proxyID == refID) return true;return false;}'), owns
print('PASS gear proxy orphans: every gear form swept, live slots kept, one-body aircraft included')
