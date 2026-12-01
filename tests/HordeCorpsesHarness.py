"""Exercise the production corpse tracker with engine retirement callbacks."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = '\n'.join(line for line in (root / 'drivables/HordeCorpses.cpp').read_text().splitlines()
                   if not line.startswith('#include'))

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <vector>
#include "drivables/HordeCorpses.h"

constexpr uint32_t kFormType_Creature = 0x3C;
struct TESForm { uint32_t refID = 0, typeID = kFormType_Creature; };
struct NiBound { bool visible = true; float radius = 20; };
struct NiNode { NiBound* m_kWorldBound = nullptr; };
struct TESObjectREFR : TESForm {};
struct Actor : TESObjectREFR {
	TESForm* baseForm = nullptr;
	bool deleted = false, disabled = false, dead = true, nodePresent = true;
	NiBound bound;
	NiNode node;
	bool IsDeleted() const { return deleted; }
	bool GetDisabled() const { return disabled; }
	bool GetDead() const { return dead; }
	NiNode* GetRefNiNode() { return nodePresent ? &node : nullptr; }
};

namespace Drivables {
	static std::map<uint32_t, std::unique_ptr<Actor>> actors;
	static TESForm base, otherBase;
	static uint32_t world = 1;
	static std::vector<uint32_t> retired;
	static std::function<void(uint32_t)> callback;
	static uint32_t depth = 0, maxDepth = 0;
	TESForm* LookupForm(uint32_t id) {
		auto it = actors.find(id);
		return it == actors.end() ? nullptr : it->second.get();
	}
	uint32_t SpawnedActorWorld() { return world; }
	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float = 2) {
		Actor* actor = static_cast<Actor*>(ref);
		assert(actor->dead && !actor->disabled && !actor->deleted);
		const uint32_t id = actor->refID;
		actor->disabled = true;
		retired.push_back(id);
		++depth;
		if (depth > maxDepth) maxDepth = depth;
		if (callback) { auto call = callback; call(id); }
		--depth;
		return true;
	}
	namespace HordeView {
		bool Visible(const NiBound& bound, float margin) {
			assert(margin >= 64);
			return bound.visible || !std::isfinite(bound.radius) || bound.radius <= 0;
		}
	}
}
'''

tests = r'''
using namespace Drivables;
namespace Corpses = Drivables::HordeCorpses;

static Actor& Add(uint32_t id, bool visible = true)
{
	auto actor = std::make_unique<Actor>();
	actor->refID = id;
	actor->baseForm = &base;
	actor->bound.visible = visible;
	actor->node.m_kWorldBound = &actor->bound;
	Actor& result = *actor;
	actors[id] = std::move(actor);
	return result;
}

static void Populate(uint32_t count, bool visible = false, uint32_t start = 1)
{
	for (uint32_t id = start; id < start + count; id++) {
		Add(id, visible);
		Corpses::Track(id);
	}
}

static void Fresh()
{
	Corpses::Reset();
	actors.clear();
	retired.clear();
	callback = {};
	world++;
	base.refID = 1000;
	otherBase.refID = 1001;
	depth = maxDepth = 0;
}

static void Policy()
{
	Fresh();
	Populate(20);
	Corpses::Update(1.0f);
	Corpses::Update(0.49f);
	assert(retired.empty());
	Corpses::Update(0.02f);
	assert((retired == std::vector<uint32_t>{1, 2}));
	Corpses::Update(0);
	assert((retired == std::vector<uint32_t>{1, 2, 3, 4}));
	Corpses::Update(100);
	assert(retired.size() == 4);

	Fresh();
	Populate(8, true, 20);
	Corpses::Update(1);
	Populate(12, true, 1);
	Corpses::Update(2);
	assert(retired.empty());
	for (auto& entry : actors) entry.second->bound.visible = false;
	Corpses::Update(0);
	assert((retired == std::vector<uint32_t>{20, 21}));

	Fresh();
	Populate(20, true);
	actors[1]->nodePresent = false;
	actors[2]->node.m_kWorldBound = nullptr;
	actors[3]->bound.radius = std::numeric_limits<float>::quiet_NaN();
	actors[4]->bound.radius = 0;
	for (uint32_t id = 1; id <= 4; id++) actors[id]->bound.visible = false;
	Corpses::Update(10);
	assert(retired.empty());
	Corpses::Clear();
	assert(retired.size() == 20);

	Fresh();
	Populate(17);
	Corpses::Update(std::numeric_limits<float>::quiet_NaN());
	Corpses::Update(std::numeric_limits<float>::infinity());
	Corpses::Update(-100);
	Corpses::Update(1.49f);
	assert(retired.empty());
	Corpses::Update(0.02f);
	assert(retired.size() == 1);
}

static void Ownership()
{
	Fresh();
	Populate(20);
	actors.erase(1);
	actors[2]->deleted = true;
	actors[3]->disabled = true;
	actors[4]->dead = false;
	Corpses::Update(2);
	assert(retired.empty());
	Corpses::Clear();
	assert(retired.size() == 16 && retired.front() == 5);

	Fresh();
	Populate(20);
	Actor* old = actors[1].release();
	Add(1, false);
	delete old;
	actors[2]->baseForm = &otherBase;
	actors[3]->typeID = 1;
	actors[4]->baseForm = nullptr;
	Corpses::Update(2);
	assert(retired.empty());
	Corpses::Clear();
	assert(retired.size() == 16 && retired.front() == 5);

	Fresh();
	Populate(20);
	world++;
	Corpses::Update(2);
	Corpses::Clear();
	assert(retired.empty());

	Fresh();
	Add(1).dead = false;
	Add(2).disabled = true;
	Add(3).deleted = true;
	Add(4).typeID = 1;
	Add(5).baseForm = nullptr;
	for (uint32_t id = 0; id <= 6; id++) Corpses::Track(id);
	Corpses::Clear();
	assert(retired.empty());

	Fresh();
	Populate(140, true);
	for (uint32_t id = 1; id <= 140; id++) Corpses::Track(id);
	Corpses::Update(10);
	assert(retired.empty());
	Corpses::Clear();
	assert(retired.size() == 128);
	for (uint32_t id = 129; id <= 140; id++) assert(!actors[id]->disabled);

	Fresh();
	Populate(20);
	Corpses::Reset();
	Corpses::Update(100);
	Corpses::Clear();
	assert(retired.empty());
}

static void Lifetime()
{
	Fresh();
	Populate(20);
	callback = [](uint32_t id) { actors.erase(id); actors.erase(2); Corpses::Update(100); };
	Corpses::Update(2);
	assert((retired == std::vector<uint32_t>{1}) && maxDepth == 1);
	callback = {};
	Corpses::Update(0);
	assert((retired == std::vector<uint32_t>{1, 3, 4}));

	Fresh();
	Populate(20);
	callback = [](uint32_t) { actors[2]->bound.visible = true; };
	Corpses::Update(2);
	assert((retired == std::vector<uint32_t>{1}));

	Fresh();
	Populate(20);
	callback = [](uint32_t) { Corpses::Reset(); world++; };
	Corpses::Update(2);
	assert((retired == std::vector<uint32_t>{1}));
	callback = {};
	Corpses::Clear();
	assert(retired.size() == 1);

	Fresh();
	Populate(20);
	callback = [](uint32_t) { Corpses::Clear(); Corpses::Update(100); };
	Corpses::Update(2);
	assert(retired.size() == 20 && maxDepth == 1);

	Fresh();
	Populate(20);
	callback = [](uint32_t) { Corpses::Clear(); Corpses::Reset(); };
	Corpses::Update(2);
	assert((retired == std::vector<uint32_t>{1}));

	Fresh();
	Populate(20, true);
	callback = [](uint32_t id) { actors.erase(id); actors.erase(2); Corpses::Clear(); Corpses::Update(100); };
	Corpses::Clear();
	assert(retired.size() == 19 && retired[1] == 3 && maxDepth == 1);

	Fresh();
	Populate(20, true);
	callback = [](uint32_t) { Corpses::Reset(); world++; actors.clear(); Populate(20, false, 100); };
	Corpses::Clear();
	assert((retired == std::vector<uint32_t>{1}));
	callback = {};
	Corpses::Update(100);
	assert(retired.size() == 1);
	Corpses::Reset();
}

int main()
{
	Policy();
	Ownership();
	Lifetime();
	puts("horde corpses: age, cap, camera, identity, bounds, reset and callback lifetime passed");
}
'''

with TemporaryDirectory(prefix='horde-corpses-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(fixture + source + tests)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined',
                                                            '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(root),
                        *flags, str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
