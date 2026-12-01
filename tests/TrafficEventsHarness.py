"""Exercise the production traffic event queue: the onhit handler only records refids, the traffic
update drains them on its own thread before walking its rides, duplicates fold, a full queue counts its
drops, and concurrent writers lose nothing that fits. a rider's death needs no event: the ownership
audit beside the drain finds dead, deleted and disabled riders itself."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/TrafficEvents.cpp').read_text()
drivables = (root / 'Drivables.cpp').read_text()
traffic = (root / 'drivables/Traffic.cpp').read_text()
strip = lambda text: '\n'.join(line for line in text.splitlines() if not line.startswith('#include'))


def block(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


for handler in ('void OnHitEvent(void* parameters)', 'void OnDeathEvent(void* parameters)'):
    body = block(drivables, handler)
    for direct in ('Traffic::NoteAttacked', 'TrafficOwnership::', 'TrafficLeftovers::'):
        assert direct not in body, (handler, direct)
assert 'TrafficEvents::QueueHit(victim->refID)' in block(drivables, 'void OnHitEvent(void* parameters)')
assert 'TrafficEvents::' not in block(drivables, 'void OnDeathEvent(void* parameters)'), 'a death is found by the ownership audit'
assert 'attackerID && attackerID != victim->refID) TrafficEvents::QueueHit(victim->refID)' in block(drivables, 'void OnHitEvent(void* parameters)'), \
    'a hit nobody dealt puts no ride under fire'
update = block(traffic, 'void Update(float dt)')
assert update.index('TrafficEvents::Drain();') < update.index('UpdateTracked(pc);')
assert update.index('TrafficEvents::Drain();') < update.index('if (!pc || !pc->parentCell) return;')
assert update.index('TrafficEvents::Drain();') < update.index('TrafficOwnership::Audit(dt);') < update.index('if (!pc || !pc->parentCell) return;'), \
    'the ownership audit runs every update, in interiors and before the walk'
assert 'TrafficOwnership::Clear();' in block(traffic, 'void OnWorldReset()')
assert 'QueueDeath' not in source and 'RiderGone' not in source
assert 'TrafficEvents::Clear();' in block(traffic, 'void OnWorldReset()')
project = (root / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
assert 'drivables\\TrafficEvents.cpp' in project and 'drivables\\TrafficEvents.h' in project

fixture = r'''
#include <atomic>
#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>
using UInt32 = unsigned;
struct TESForm { UInt32 refID = 0; bool actor = false; bool IsActor() { return actor; } };
struct TESObjectREFR : TESForm { bool deleted = false; bool IsDeleted() { return deleted; } };
namespace Drivables {
	std::map<UInt32, TESObjectREFR*> forms;
	std::vector<UInt32> attacked;
	std::vector<std::string> logs;
	TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
	template <class... A> void Log(const char* f, A...) { logs.push_back(f); }
	namespace Traffic { void NoteAttacked(UInt32 id) { attacked.push_back(id); } }
}
'''

tests = r'''
using namespace Drivables;
static void Fresh() { TrafficEvents::Clear(); attacked.clear(); logs.clear(); forms.clear(); }
int main() {
	// nothing is applied until the drain, duplicates fold and zero is ignored
	Fresh();
	TrafficEvents::QueueHit(0xFF000001); TrafficEvents::QueueHit(0xFF000001); TrafficEvents::QueueHit(0);
	assert(attacked.empty());
	TrafficEvents::Drain();
	assert(attacked.size() == 1 && attacked[0] == 0xFF000001);
	TrafficEvents::Drain();
	assert(attacked.size() == 1);

	// a full queue keeps what it holds and counts the rest
	Fresh();
	for (UInt32 i = 1; i <= 70; ++i) TrafficEvents::QueueHit(0xFF000100 + i);
	TrafficEvents::Drain();
	assert(attacked.size() == 64 && logs.size() == 1);
	TrafficEvents::Drain(); assert(logs.size() == 1);

	// a world reset discards what was pending
	Fresh(); TrafficEvents::QueueHit(5); TrafficEvents::QueueHit(6); TrafficEvents::Clear(); TrafficEvents::Drain();
	assert(attacked.empty() && logs.empty());

	// writers on other threads while the main thread drains: every id that fits arrives once or more
	Fresh();
	std::vector<std::thread> writers;
	for (UInt32 t = 0; t < 4; ++t)
		writers.emplace_back([t]() { for (UInt32 i = 0; i < 2000; ++i) TrafficEvents::QueueHit(0xFF001000 + t * 8 + (i % 8)); });
	for (int n = 0; n < 2000; ++n) TrafficEvents::Drain();
	for (auto& w : writers) w.join();
	TrafficEvents::Drain();
	std::set<UInt32> seen(attacked.begin(), attacked.end());
	assert(seen.size() == 32 && logs.empty());
	puts("traffic events: the hit handler only queues, drain and ownership audit before the walk, fold, drops counted, concurrent writers passed");
}
'''

with TemporaryDirectory(prefix='traffic-events-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(fixture + strip(source) + tests)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined',
                                                            '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-unused-function', '-pthread', *flags,
                        str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
