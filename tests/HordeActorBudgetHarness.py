"""Exercise production horde actor placement against shared budgets and callbacks."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/Horde.cpp').read_text()


def function(name):
    match = re.search(r'(?m)^\t(?:static )?[^\n]+\b' + name + r'\([^;\n]*\)\s*\n\t\{', source)
    assert match, name
    opening = source.index('{', match.start())
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[match.start():end] + '\n'


budget = '\n'.join(line for line in (root / 'drivables/HordeWorkBudget.cpp').read_text().splitlines()
                   if not line.startswith('#include'))
body = '\n'.join(function(name) for name in ('Value', 'CurrentRun', 'ResolveGhoul', 'Prune',
                                             'Recycle', 'Swappable', 'Ram', 'Spawn', 'Refill', 'Stop', 'StopChallenge', 'Reset'))
fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include "drivables/HordeWorkBudget.h"
#define __cdecl
using UInt32 = uint32_t;
namespace HordeWorkBudget = Drivables::HordeWorkBudget;

struct NiVector3 { float x = 0, y = 0, z = 0; };
constexpr uint32_t kFormType_Creature = 0x3C;
struct TESForm { uint32_t refID = 0, typeID = kFormType_Creature; };
struct Cell { TESForm* worldSpace = nullptr; };
struct TESObjectREFR : TESForm {
	NiVector3 position, rotation;
	Cell* parentCell = nullptr;
	bool deleted = false, disabled = false, actor = true;
	bool IsDeleted() const { return deleted; }
	bool GetDisabled() const { return disabled; }
	bool IsActor() const { return actor; }
};
struct Actor : TESObjectREFR {
	bool dead = false;
	bool GetDead() const { return dead; }
};
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); };
struct TESGlobal { float data = 0; };
struct Globals {
	TESGlobal* active = nullptr;
	TESGlobal* alive = nullptr;
	TESGlobal* recycleDistance = nullptr;
	TESGlobal* ringDistance = nullptr;
	TESGlobal* waveSeconds = nullptr;
	TESGlobal* targetMin = nullptr;
	TESGlobal* targetMax = nullptr;
};

static std::unique_ptr<PlayerCharacter> player;
static std::map<uint32_t, std::unique_ptr<Actor>> actors;
static TESForm world, pool;
static Cell cell{&world};
static TESForm* s_world = &world;
static TESForm* s_pool = &pool;
static TESGlobal active, alive, targetMin, targetMax;
static Globals s_globals;
static unsigned s_epoch = 0, s_runSerial = 0;
static bool s_challenge = true, s_stopping = false, s_lastPlayerValid = false;
static int s_arena = 0;
static float s_waveTime = 0, s_tick = 0, s_statusTimer = 0, s_clawSound = 0;
static constexpr float kSwapBurst = 3, kSwapDistance = 300;
static constexpr float kSwapsPerSecond = 6;
static constexpr unsigned kSwapsPerFrame = 3;
static float s_swapTokens = kSwapBurst;
static unsigned s_spawned = 0, s_recycled = 0;
static std::vector<uint32_t> s_ghouls;
static std::vector<uint32_t> teleported, retired;
static std::vector<float> placedFrom;
static std::function<void()> onPlace, onTeleport;
static uint32_t nextID = 100, placeCalls = 0;
static bool placeOK = true, pointOK = true;

PlayerCharacter* PlayerCharacter::GetSingleton() { return player.get(); }

static void ReplacePlayer(float x = 0)
{
	auto next = std::make_unique<PlayerCharacter>();
	next->parentCell = &cell;
	next->position.x = x;
	player = std::move(next);
}

static Actor& Add(uint32_t id, float x, bool track = true)
{
	auto actor = std::make_unique<Actor>();
	actor->refID = id;
	actor->parentCell = &cell;
	actor->position.x = x;
	Actor& result = *actor;
	actors[id] = std::move(actor);
	if (track) s_ghouls.push_back(id);
	return result;
}

static TESForm* LookupForm(uint32_t id)
{
	auto found = actors.find(id);
	return found == actors.end() ? nullptr : found->second.get();
}

template <class... Args> static void Log(const char*, Args...) {}

namespace HordeImpostors {
	static unsigned contacts = 0;
	static bool nearest = true;
	bool TakeNearest(float, NiVector3& at, float& heading) {
		if (!nearest) return false;
		at = {10, 0, 0}; heading = 1;
		return true;
	}
	bool TakeContact(NiVector3& at, float& heading) {
		if (!contacts) return false;
		contacts--; at = {5, 0, 0}; heading = 2;
		return true;
	}
	void Add(const NiVector3&, float) {}
	void Clear(bool = false) { contacts = 0; }
}
namespace HordeCorpses { void Track(uint32_t) {} void Clear() {} void Reset() {} }
namespace HordeView { void Reset() {} }
namespace HordePerformance { void Reset() {} }
namespace HordeDiagnostics { void SetActive(bool) {} void Reset() {} }

static bool PickPoint(PlayerCharacter* pc, NiVector3& at)
{
	assert(pc == player.get());
	if (!HordeWorkBudget::TakeProbe(true) || !pointOK) return false;
	at = {pc->position.x + 100, 0, 0};
	return true;
}

static void TeleportActor(Actor* actor, const NiVector3& at)
{
	assert(std::find(s_ghouls.begin(), s_ghouls.end(), actor->refID) != s_ghouls.end());
	teleported.push_back(actor->refID);
	actor->position = at;
	if (onTeleport) { auto callback = onTeleport; callback(); }
}

static TESObjectREFR* PlaceAtMe(TESObjectREFR* pc, TESForm* base, UInt32 count, UInt32 distance, UInt32 direction, float health)
{
	assert(pc == player.get() && base == s_pool && count == 1 && !distance && !direction && !health);
	placeCalls++;
	placedFrom.push_back(pc->position.x);
	if (!placeOK) return nullptr;
	Actor* ref = &Add(nextID++, pc->position.x, false);
	if (onPlace) { auto callback = onPlace; callback(); }
	return ref;
}
static const uintptr_t kAddr_PlaceAtMe = reinterpret_cast<uintptr_t>(&PlaceAtMe);

static void SafeDeleteSpawnedRef(Actor* actor)
{
	assert(s_stopping && !s_challenge && s_ghouls.empty());
	retired.push_back(actor->refID);
	actors.erase(actor->refID);
}
'''

tests = r'''
static void Fresh()
{
	onPlace = onTeleport = {};
	Reset();
	actors.clear();
	ReplacePlayer();
	s_world = &world;
	s_pool = &pool;
	s_globals = {&active, &alive, nullptr, nullptr, nullptr, &targetMin, &targetMax};
	active.data = 2;
	alive.data = 987;
	targetMin.data = targetMax.data = 20;
	s_challenge = true;
	s_arena = 0;
	s_spawned = s_recycled = 0;
	teleported.clear(); retired.clear(); placedFrom.clear();
	placeCalls = 0;
	nextID = 100;
	placeOK = pointOK = true;
	HordeImpostors::nearest = true;
	HordeWorkBudget::Begin(1);
}

static void PlacementBudget()
{
	Fresh();
	Add(1, 3000); Add(2, 3100); Add(3, 3200);
	HordeImpostors::contacts = 1;
	Ram(player.get());
	assert(teleported.size() == 1);
	assert(HordeWorkBudget::ActorsLeft() == 2);
	assert(Recycle(player.get(), HordeWorkBudget::ActorsLeft()) == 2);
	assert(Spawn(player.get(), 100) == 0);
	Refill(player.get());
	assert(teleported.size() == 3 && placeCalls == 0 && HordeWorkBudget::ActorsLeft() == 0);
	HordeWorkBudget::Begin(1);
	Refill(player.get());
	assert(teleported.size() == 5 && placeCalls == 2 && s_ghouls.size() == 5 && alive.data == 5);

	Fresh();
	assert(Spawn(player.get(), 100) == 2);
	assert(teleported.size() == 2 && placeCalls == 2 && s_ghouls.size() == 2);
	Refill(player.get());
	assert(placeCalls == 2);

	Fresh();
	placeOK = false;
	assert(Spawn(player.get(), 100) == 0 && placeCalls == 1 && HordeWorkBudget::ActorsLeft() == 1);
	HordeImpostors::nearest = false; pointOK = false;
	assert(Spawn(player.get(), 100) == 0 && placeCalls == 1 && HordeWorkBudget::ActorsLeft() == 0);
}

static void ImpactAllowance()
{
	for (unsigned fps : {20u, 30u, 60u, 75u, 120u}) {
		Fresh();
		for (unsigned i = 1; i <= 8; ++i) Add(i, 1000 + float(i));
		HordeWorkBudget::Reset();
		for (unsigned frame = 0; frame < fps * 10; ++frame) {
			HordeWorkBudget::Begin(1.0f / fps);
			while (HordeWorkBudget::TakeActor()) {}
			for (auto& pair : actors) pair.second->position.x = 1000 + float(pair.first);
			unsigned before = teleported.size();
			HordeImpostors::contacts = Swappable(player.get(), 1.0f / fps);
			Ram(player.get());
			assert(teleported.size() - before <= kSwapsPerFrame);
			assert(HordeWorkBudget::ActorsLeft() == 0);
		}
		assert(teleported.size() >= 62 && teleported.size() <= 63);
	}
}

static void RefetchPlayer()
{
	Fresh();
	Add(1, 3000); Add(2, 3100);
	onTeleport = [](){ onTeleport = {}; ReplacePlayer(10000); };
	assert(Recycle(player.get(), 2) == 2 && teleported.size() == 2);

	Fresh();
	Add(1, 1000); Add(2, 2000);
	HordeImpostors::contacts = 2;
	onTeleport = [](){ onTeleport = {}; ReplacePlayer(-2000); };
	Ram(player.get());
	assert((teleported == std::vector<uint32_t>{2, 1}));

	Fresh();
	onPlace = [](){ onPlace = {}; ReplacePlayer(500); };
	assert(Spawn(player.get(), 2) == 2);
	assert((placedFrom == std::vector<float>{0, 500}));

	Fresh();
	onTeleport = [](){ onTeleport = {}; ReplacePlayer(700); };
	assert(Spawn(player.get(), 2) == 2);
	assert((placedFrom == std::vector<float>{0, 700}));

	Fresh();
	Add(1, 3000);
	onTeleport = [](){ onTeleport = {}; ReplacePlayer(20000); };
	Refill(player.get());
	assert(teleported.size() == 2 && placeCalls == 1 && placedFrom.front() == 20000);
}

static void CancelContinuation()
{
	for (bool changeRun : {false, true}) {
		Fresh(); Add(1, 3000); Add(2, 3100);
		onTeleport = [changeRun](){ if (changeRun) ++s_runSerial; else ++s_epoch; };
		assert(Recycle(player.get(), 2) == 0 && teleported.size() == 1 && s_recycled == 0);

		Fresh(); Add(1, 1000); Add(2, 2000); HordeImpostors::contacts = 2;
		onTeleport = [changeRun](){ if (changeRun) ++s_runSerial; else ++s_epoch; };
		Ram(player.get());
		assert(teleported.size() == 1 && s_recycled == 0 && s_swapTokens == kSwapBurst);

		Fresh();
		onPlace = [changeRun](){ if (changeRun) ++s_runSerial; else ++s_epoch; };
		assert(Spawn(player.get(), 2) == 0 && placeCalls == 1 && teleported.empty() && s_ghouls.empty());

		Fresh();
		onTeleport = [changeRun](){ if (changeRun) ++s_runSerial; else ++s_epoch; };
		assert(Spawn(player.get(), 2) == 1 && placeCalls == 1 && teleported.size() == 1);

		Fresh(); Add(1, 3000);
		onTeleport = [changeRun](){ if (changeRun) ++s_runSerial; else ++s_epoch; };
		Refill(player.get());
		assert(teleported.size() == 1 && placeCalls == 0 && alive.data == 987);
	}

	Fresh();
	onTeleport = [](){ StopChallenge(); };
	assert(Spawn(player.get(), 2) == 1);
	assert((retired == std::vector<uint32_t>{100}) && s_ghouls.empty() && actors.empty());
	assert(!s_stopping && !s_challenge && active.data == 0 && placeCalls == 1);

	Fresh();
	onPlace = [](){ Reset(); actors.clear(); player.reset(); };
	assert(Spawn(player.get(), 2) == 0 && teleported.empty() && s_ghouls.empty());

	Fresh(); Add(1, 3000); Add(2, 3100);
	onTeleport = [](){ Reset(); actors.clear(); player.reset(); };
	Refill(player.get());
	assert(teleported.size() == 1 && placeCalls == 0 && s_ghouls.empty());
}

int main()
{
	PlacementBudget();
	ImpactAllowance();
	RefetchPlayer();
	CancelContinuation();
	puts("horde actor budget: two ordinary placements, independent impact allowance, player refetch, run cancellation and pre-teleport ownership passed");
}
'''

with TemporaryDirectory(prefix='horde-actors-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(fixture + budget + body + tests)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined',
                                                            '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(root),
                        *flags, str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
