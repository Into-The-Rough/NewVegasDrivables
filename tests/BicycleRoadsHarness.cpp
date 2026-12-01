#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <vector>
#include "drivables/BicycleRoads.h"
#define _strnicmp strncasecmp
#include "drivables/RoadSurfaceModel.h"
using UInt32 = uint32_t;

struct NiVector3 { float x = 0, y = 0, z = 0; };

struct NiBound {
	NiVector3 center;
	float radius = 100;
};

struct NiAVObject {
	NiBound* m_kWorldBound = nullptr;

	struct { NiVector3 translate; } m_transformWorld;
};

struct NiNode : NiAVObject {};

enum {
	kFormType_TESObjectSTAT = 32,
	kFormType_BGSStaticCollection = 33
};
struct TESObjectCELL;
static unsigned locks = 0, enters = 0, frame = 1;
static void (*onLock)() = nullptr;

struct Base {
	unsigned typeID = kFormType_TESObjectSTAT;
	const char* model = "Landscape\\Roads\\WastelandRoadCurveLongL.NIF";

	const char* GetModelPath() { return model; }
};

struct TESObjectREFR {
	Base* baseForm = nullptr;
	uint32_t refID = 0;
	TESObjectCELL* parentCell = nullptr;
	NiNode* root = nullptr;
	bool deleted = false, disabled = false, reference = true;

	bool IsDeleted() { return deleted; }

	bool GetDisabled()
	{
		assert(!locks);
		return disabled;
	}

	bool GetIsReference() { return reference; }

	NiNode* GetRefNiNode() { return root; }
};

struct TESWorldSpace { TESObjectCELL* cell = nullptr; };

struct TESObjectCELL {
	uint32_t refID = 1;
	TESWorldSpace* worldSpace = nullptr;
	bool attached = true;

	struct List {
		std::vector<TESObjectREFR*> refs;

		struct Iterator {
			List& list;
			size_t index = 0;

			explicit operator bool() const { return index < list.refs.size(); }

			void operator++() { ++index; }

			TESObjectREFR* Get()
			{
				assert(locks);
				return list.refs[index];
			}
		};

		Iterator Begin() { return {*this}; }
	} objectList;

	bool IsAttached() { return attached; }

	void RefLockEnter()
	{
		++locks;
		++enters;
		if (onLock) onLock();
	}

	void RefLockLeave()
	{
		assert(locks == 1);
		--locks;
	}
};

struct GridCellArray {
	uint32_t gridSize = 0;
	TESObjectCELL** gridCells = nullptr;
};

struct TES {
	GridCellArray* gridCellArray = nullptr;
	static TES* GetSingleton();
};

static TES tes;

TES* TES::GetSingleton() { return &tes; }

namespace Drivables {
	uint32_t DrivablesFrame() { return frame; }

	static std::vector<TESObjectREFR*> forms;

	TESObjectREFR* LookupForm(uint32_t id)
	{
		assert(!locks);
		for (auto* ref : forms)
			if (ref->refID == id) return ref;
		return nullptr;
	}

	namespace WheelClearance {
		struct Scene {
			TESObjectREFR* vehicle;
			uint8_t* root;
			uint32_t refID;
			float dt;
		};
	}
}

//PRODUCTION

static Drivables::WheelClearance::Scene* reentrantScene;

static void Reenter()
{
	assert(Drivables::BicycleRoads::Nearby(*reentrantScene).count == 0);
}

int main()
{
	using namespace Drivables;
	using namespace BicycleRoads;
	Base base;
	NiBound bound;
	NiNode root;
	root.m_kWorldBound = &bound;
	TESObjectCELL parent, neighbour, persistent, foreign, unloaded;
	TESWorldSpace world{&persistent}, otherWorld;
	parent.worldSpace = neighbour.worldSpace = persistent.worldSpace = unloaded.worldSpace = &world;
	foreign.worldSpace = &otherWorld;
	unloaded.attached = false;
	TESObjectREFR road{&base, 42, &parent, &root};
	forms = {&road};
	const char* models[] = {"landscape/roads/road.nif", "SCOL\\SCOLRoadStrWaveCapped01b.NIF",
		"scol/ScolGSGasRoadIncline.NIF", "SCOL\\SCOLRoadStraightLongBCapped02b.NIF"};
	for (const char* model : models) {
		base.model = model;
		assert(Resolve(42) == &root);
		base.typeID = kFormType_BGSStaticCollection;
		assert(Resolve(42) == &root);
		base.typeID = kFormType_TESObjectSTAT;
	}
	for (const char* model : {"architecture/roadroof.nif", "SCOL/house.nif", "SCOL", "", "landscape/roadsX/road.nif"}) {
		base.model = model;
		assert(!Resolve(42));
	}
	base.model = nullptr;
	assert(!Resolve(42));
	base.model = models[1];
	base.typeID = 34;
	assert(!Resolve(42));
	base.typeID = kFormType_BGSStaticCollection;
	road.deleted = true;
	assert(!Resolve(42));
	road.deleted = false;
	road.disabled = true;
	assert(!Resolve(42));
	road.disabled = false;
	road.reference = false;
	assert(!Resolve(42));
	road.reference = true;
	road.root = nullptr;
	assert(!Resolve(42));
	road.root = &root;
	parent.attached = false;
	assert(!Resolve(42));
	parent.attached = true;
	assert(!Resolve(99));

	TESObjectREFR bike{nullptr, 1, &parent, &root};
	NiNode bikeRoot;
	WheelClearance::Scene scene{&bike, (uint8_t*)&bikeRoot, 1, .01f};
	TESObjectCELL* cells[] = {&neighbour, &parent, &unloaded, &foreign};
	GridCellArray grid{2, cells};
	tes.gridCellArray = &grid;
	neighbour.objectList.refs = {&road};
	persistent.objectList.refs = {&road};
	foreign.objectList.refs = {&road};
	reentrantScene = &scene;
	onLock = Reenter;
	auto nearby = Nearby(scene);
	onLock = nullptr;
	assert(nearby.count == 1 && nearby.ids[0] == 42 && !nearby.limited);
	assert(enters == 3 && !locks);
	unsigned previous = enters;
	for (int i = 0; i < 10; ++i) {
		scene.dt = 1;
		Nearby(scene);
	}
	assert(enters == previous);
	scene.dt = .01f;
	++frame;
	Nearby(scene);
	assert(enters == previous);
	for (int i = 0; i < 26; ++i) {
		++frame;
		Nearby(scene);
	}
	assert(enters > previous);
	previous = enters;
	bikeRoot.m_transformWorld.translate.x = 200;
	Nearby(scene);
	assert(enters > previous);
	previous = enters;
	frame += 2;
	Nearby(scene);
	assert(enters > previous);
	previous = enters;
	frame = 1;
	Nearby(scene);
	assert(enters > previous);

	bound.center.x = 2000;
	bound.radius = 2000;
	frame += 2;
	assert(Nearby(scene).count == 1);
	bound.radius = 10;
	frame += 2;
	assert(Nearby(scene).count == 0);
	bound.radius = NAN;
	frame += 2;
	assert(Nearby(scene).count == 0);
	bound.center.x = 0;
	bound.radius = 100;

	std::vector<TESObjectREFR> many(40, road);
	parent.objectList.refs.clear();
	for (unsigned i = 0; i < many.size(); ++i) {
		many[i].refID = 100 + i;
		parent.objectList.refs.push_back(&many[i]);
	}
	frame += 2;
	nearby = Nearby(scene);
	assert(nearby.count == kCapacity && nearby.limited && !locks);
	parent.objectList.refs.assign(33000, nullptr);
	parent.objectList.refs.push_back(&road);
	frame += 2;
	nearby = Nearby(scene);
	assert(nearby.count == 0 && nearby.limited && !locks);
	parent.objectList.refs.clear();
	grid.gridSize = 12;
	frame += 2;
	assert(Nearby(scene).limited);
	scene.vehicle = nullptr;
	assert(Nearby(scene).count == 0);
	puts("PASS bicycle roads: static/SCOL eligibility, deleted/disabled/unloaded roots, locked attached-cell snapshot, neighbour/persistent cells, world isolation, duplicate refs, frame/time/movement cache, reentry and bounded scans");
}
