"""A rider robbed off its ride: the production RobbedRider run against stub actors (every rider takes the engine's attacked
reaction so the assault is a crime, armed or aggressive chases with combat started only when that reaction left it out
of the fight, anyone else drops the crime it was handed from its own list and the fight with the thief, a rider the
reaction destroyed is never touched again), and the wiring that has
the rob call it before the shove."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(name):
	return (ROOT / name).read_text(encoding='utf-8')


def squash(text):
	return re.sub(r'\s+', '', text)


def block(source, signature):
	start = source.index(signature)
	brace = source.index('{', start)
	end, depth = brace + 1, 1
	while depth:
		depth += (source[end] == '{') - (source[end] == '}')
		end += 1
	return source[start:end]


FIXTURE = r'''
#include <algorithm>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
using UInt32 = unsigned;
enum { kAVCode_Aggression = 0 };
template <class Item> struct tList {
	struct Node { Item* data = nullptr; Node* next = nullptr; };
	Node m_listHead;
	Node* Head() const { return const_cast<Node*>(&m_listHead); }
};
class Crime { int id = 0; };
static std::vector<Crime*> heldList;
static tList<Crime> heldNodes[64];
static tList<Crime>* Rebuild()
{
	if (heldList.empty()) { heldNodes[0] = tList<Crime>(); return &heldNodes[0]; }
	for (size_t i = 0; i < heldList.size(); i++) {
		heldNodes[i].m_listHead.data = heldList[i];
		heldNodes[i].m_listHead.next = i + 1 < heldList.size() ? &heldNodes[i + 1].m_listHead : nullptr;
	}
	return &heldNodes[0];
}
struct ExtraDataList { int unused = 0; };
struct TESForm { UInt32 refID = 0; bool actor = true; bool IsActor() const { return actor; } };
struct Actor : TESForm {
	ExtraDataList extraDataList;
	void* baseProcess = (void*)1; void* parentCell = (void*)1; bool deleted = false, dead = false;
	bool isInCombat = false; Actor* combatTarget = nullptr;
	TESForm* weapon = nullptr;
	struct { float aggression = 0; float GetActorValue(UInt32 code) { assert(code == kAVCode_Aggression); return aggression; } } avOwner;
	bool IsDeleted() const { return deleted; }
	bool GetDead() const { return dead; }
	unsigned stops = 0;
	void StopCombat(Actor* target) { assert(!target); ++stops; isInCombat = false; combatTarget = nullptr; }
};
static Actor rider, thief, other;
static std::vector<Actor*> world;
TESForm* LookupForm(UInt32 id)
{
	for (Actor* a : world)
		if (a->refID == id) return a;
	return nullptr;
}
static Crime oldCrime, assault, extra[40];
static unsigned attacks = 0, evaluations = 0, starts = 0, removals = 0;
static bool reactionFights = false, reactionReplaces = false, reactionRecords = false;
template<class R = void, class T, class... A> R ThisCall(UInt32 address, T* object, A... args)
{
	if constexpr (sizeof...(A) == 0) {
		if (address == 0x41CF00) { assert((void*)object == &rider.extraDataList); return (R)Rebuild(); }
		assert(address == 0x8A1710 && (void*)object == &rider);
		return (R)rider.weapon;
	} else if constexpr (sizeof...(A) == 1) {
		assert(address == 0x905330 && (void*)object == &heldNodes[0]);
		Crime* item = *[](auto a) { return a; }(args...);
		heldList.erase(std::remove(heldList.begin(), heldList.end(), item), heldList.end());
		++removals;
		return R();
	} else {
		auto tuple = std::vector<long>{(long)args...};
		if (address == 0x8A6CE0) { assert((void*)object == &rider && tuple[0] == 0 && tuple[1] == 0); ++evaluations; return R(); }
		assert(address == 0x8987F0 && (void*)object == &rider && tuple[0] == (long)&thief && tuple[1] == 0);
		++attacks;
		if (reactionRecords) heldList.push_back(&assault);
		if (reactionFights) { rider.isInCombat = true; rider.combatTarget = &thief; }
		if (reactionReplaces) { world[0] = &other; other.refID = rider.refID; }
		return R();
	}
}
namespace Drivables {
	std::vector<std::string> logs;
	void Log(const char* format, ...)
	{
		char line[256];
		va_list args;
		va_start(args, format);
		vsnprintf(line, sizeof(line), format, args);
		va_end(args);
		logs.push_back(line);
	}
	namespace NativeOwnership {
		void StartCombatWith(Actor* actor, Actor* target) { assert(actor == &rider && target == &thief); ++starts; }
	}
}
'''

TESTS = r'''
using namespace Drivables;
static void Fresh()
{
	rider = Actor(); rider.refID = 0x31; thief = Actor(); thief.refID = 0x14; other = Actor();
	world = {&rider, &thief};
	heldList.clear();
	attacks = evaluations = starts = removals = 0; reactionFights = reactionReplaces = reactionRecords = false; logs.clear();
}
int main()
{
	static TESForm pistol;
	//bare handed and unaggressive: the engine's reaction raises the assault, the rider drops the grudge it was handed
	//and the fight it was put in, keeps one it already held, and its package is asked for again
	Fresh(); heldList = {&oldCrime}; reactionRecords = reactionFights = true;
	assert(!RobbedRider::Answer(0x31, 0x14) && attacks == 1 && starts == 0 && evaluations == 1);
	assert(heldList.size() == 1 && heldList[0] == &oldCrime && removals == 1);
	assert(rider.stops == 1 && !rider.isInCombat);
	assert(logs.back() == "rob: rider 00000031 lets 00000014 go, unarmed, aggression 0, its grudge for 1 crime dropped");
	//a reaction that raised nothing and started no fight leaves both alone
	Fresh();
	assert(!RobbedRider::Answer(0x31, 0x14) && attacks == 1 && removals == 0 && rider.stops == 0 && evaluations == 1);
	assert(logs.back() == "rob: rider 00000031 lets 00000014 go, unarmed, aggression 0, its grudge for 0 crimes dropped");
	//a fight with someone else is not the thief's to stop
	Fresh(); rider.isInCombat = true; rider.combatTarget = &other;
	assert(!RobbedRider::Answer(0x31, 0x14) && rider.stops == 0);
	//a list too long to tell old from new is left whole
	Fresh(); for (auto& c : extra) heldList.push_back(&c); reactionRecords = true;
	assert(!RobbedRider::Answer(0x31, 0x14) && removals == 0 && heldList.size() == 41);
	//a reaction that replaced the rider leaves the new form alone
	Fresh(); reactionRecords = reactionFights = reactionReplaces = true;
	assert(!RobbedRider::Answer(0x31, 0x14) && removals == 0 && evaluations == 0 && rider.stops == 0);
	//an equipped weapon chases, the engine's reaction first, combat started when it left the rider out of the fight
	Fresh(); rider.weapon = &pistol; reactionRecords = true;
	assert(RobbedRider::Answer(0x31, 0x14) && attacks == 1 && starts == 1 && evaluations == 0 && removals == 0);
	assert(heldList.size() == 1);
	assert(logs.back() == "rob: rider 00000031 chases 00000014, armed, aggression 0, combat started");
	//aggression from the engine's Aggressive up chases bare handed, a reaction that already fights is left to it
	Fresh(); rider.avOwner.aggression = 1; reactionFights = true;
	assert(RobbedRider::Answer(0x31, 0x14) && attacks == 1 && starts == 0 && rider.stops == 0);
	assert(logs.back() == "rob: rider 00000031 chases 00000014, unarmed, aggression 1");
	Fresh(); rider.avOwner.aggression = .99f;
	assert(!RobbedRider::Answer(0x31, 0x14) && starts == 0);
	//a chaser the reaction replaced is left alone
	Fresh(); rider.weapon = &pistol; reactionReplaces = true;
	assert(RobbedRider::Answer(0x31, 0x14) && attacks == 1 && starts == 0);
	//a dead, deleted, unloaded or missing rider or thief gets nothing
	void (*gone[])() = {
		[]() { rider.dead = true; }, []() { rider.deleted = true; }, []() { rider.parentCell = nullptr; },
		[]() { rider.baseProcess = nullptr; }, []() { thief.dead = true; }, []() { world.pop_back(); },
	};
	for (auto g : gone) {
		Fresh(); g();
		assert(!RobbedRider::Answer(0x31, 0x14) && attacks == 0 && starts == 0 && evaluations == 0);
	}
	puts("robbed rider: armed and aggressive chase, the rest raise the crime and let go of it and the fight, stale riders untouched passed");
	return 0;
}
'''


def runtime():
	source = read('drivables/RobbedRider.cpp')
	body = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
	policy = '\n'.join(line for line in read('drivables/RobbedRiderPolicy.h').splitlines() if not line.startswith('#pragma'))
	with tempfile.TemporaryDirectory() as tmp:
		path = Path(tmp) / 'robbed.cpp'
		path.write_text(FIXTURE + policy + body + TESTS)
		for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined'])]:
			binary = Path(tmp) / f'robbed-{mode}'
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', *flags, str(path), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)


def wiring():
	core = read('Drivables.cpp')
	rob = squash(block(core, 'static void RobRider(UInt32 riderID, TESObjectREFR* mount)'))
	assert rob.index('RobbedRider::Answer(riderID,thief?thief->refID:0);') < rob.index('PushActorAway(')
	assert '0x8987F0' not in rob
	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	for name in ('drivables\\RobbedRider.cpp', 'drivables\\RobbedRider.h', 'drivables\\RobbedRiderPolicy.h'):
		assert name in project, name


def main():
	runtime()
	wiring()


if __name__ == '__main__':
	main()
