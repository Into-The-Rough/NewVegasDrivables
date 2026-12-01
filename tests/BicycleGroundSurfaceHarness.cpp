#include "dynamics/BicycleGroundFit.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <cfloat>
#include <algorithm>
#include <strings.h>
#define _strnicmp strncasecmp

struct NiVector3 {
	float x, y, z;

	NiVector3(float x = 0, float y = 0, float z = 0) : x(x), y(y), z(z) {}
};

class NiTriBasedGeom;
struct Bound {
	NiVector3 center;
	float radius = 100;
};

struct NiAVObject {
	Bound bound;
	Bound* m_kWorldBound = &bound;
	NiTriBasedGeom* GetTriBasedGeom();
	float extraRise = 0;
};

class NiTriBasedGeom : public NiAVObject {};
NiTriBasedGeom* NiAVObject::GetTriBasedGeom() { return static_cast<NiTriBasedGeom*>(this); }
struct NiNode : NiTriBasedGeom {};

static int allocations = 0, releases = 0, picks = 0;
static bool meshHit = true, hidden = false;
static float visualRise = 4.92784f, normalZ = 1, roadSlope = 0;

struct NiPick {
	enum {
		PICK_ALL = 0,
		PICK_FIRST = 1,
		SORT_NO = 1,
		INTERSECT_BOUND = 0,
		SORT_YES = 0,
		INTERSECT_TRIANGLE = 1,
		COORDS_WORLD = 1
	};

	struct Result {
		NiAVObject* result;
		NiVector3 intersect, normal;
	} result;

	struct Results {
		Result* hit;

		unsigned Size() { return 1; }

		Result* operator[](unsigned i)
		{
			assert(i == 0);
			return hit;
		}
	} results;

	NiAVObject* originObj;
	unsigned pickType = 0, sortType = 1, intersectType = 0, coordType = 0, numResults = 0;
	bool bFrontOnly = false, observeCull = false, retnNormal = false;

	explicit NiPick(NiAVObject* root) : result{root, {}, {}}, results{&result}, originObj(root) { ++allocations; }

	~NiPick() { ++releases; }

	bool Pick(const NiVector3& origin, const NiVector3& direction, bool append = false)
	{
		assert(!append && coordType == COORDS_WORLD);
		assert((intersectType == INTERSECT_TRIANGLE && pickType == PICK_FIRST && sortType == SORT_YES)
			|| (intersectType == INTERSECT_BOUND && pickType == PICK_ALL && sortType == SORT_NO));
		assert(bFrontOnly && observeCull && retnNormal && direction.z == -1);
		++picks;
		numResults = 0;
		float z = visualRise + result.result->extraRise + roadSlope * origin.x;
		if (!meshHit || hidden || z > origin.z) return false;
		result.intersect = {origin.x, origin.y, z};
		result.normal = {0, 0, normalZ};
		numResults = 1;
		return true;
	}
};

#include "drivables/BicycleGroundSurface.h"

static bool supported = true;
namespace Drivables::BicycleRoadPatch {
	Cache::Cache() {}
	Cache::~Cache() {}
	bool Cache::Query(NiTriBasedGeom* geometry, float x, float, float ceiling, float& height, float& normal)
	{
		if (!supported) return false;
		float z = visualRise + geometry->extraRise + roadSlope * x;
		if (z <= ceiling && z > height) {
			height = z;
			normal = normalZ;
		}
		return true;
	}
}

struct Form {
	const char* path = "Landscape\\Roads\\wastelandroadcurvelong02l.nif";

	const char* GetModelPath() { return path; }
};

struct TESObjectREFR {
	Form* baseForm;
	NiNode* root;
	bool reference = true;

	bool GetIsReference() { return reference; }

	NiNode* GetRefNiNode() { return root; }
};

struct hkpMotion {
	enum {
		kMotionType_FixedRigid = 5
	};
};

namespace Drivables {
	namespace WheelClearance {
		struct Scene {
			TESObjectREFR* vehicle;
			TESObjectREFR* ignore;
			uint32_t filterInfo;
		};
	}

	struct GroundContactTrace {
		uint32_t ownerRefID = 0;
		unsigned motionType = 0;
	};

	static Form base;
	static NiNode root, secondRoot;
	static TESObjectREFR owner{&base, &root};
	static uint32_t ownerID = 42;
	static bool collisionHit = true, lookup = true, eligible = true;
	static unsigned motion = hkpMotion::kMotionType_FixedRigid;

	namespace BicycleRoads {
		static Candidates nearby;
		NiNode* Resolve(uint32_t id)
		{
			if (!lookup || !eligible || !owner.reference) return nullptr;
			return id == 43 ? &secondRoot : owner.root;
		}
		Candidates Nearby(const WheelClearance::Scene&) { return nearby; }
	}

	static bool ProbeVisualWheelSupport(float x, float, float, uint32_t, float* height,
		TESObjectREFR*, TESObjectREFR*, GroundContactTrace* trace)
	{
		*height = roadSlope * x;
		trace->ownerRefID = ownerID;
		trace->motionType = motion;
		return collisionHit;
	}
}

//PRODUCTION
int main()
{
	using namespace Drivables;
	using namespace BicycleGroundFit;
	WheelClearance::Scene scene{nullptr, nullptr, 0};
	float ground = 0;
	{
		BicycleGroundSurface::Probe probe(scene);
		assert(probe(0, 0, 24.5f, ground) && ground == visualRise);
		assert(probe(1, 0, 24.5f, ground) && allocations == 1 && releases == 0);
		assert(probe.Queries() == 2 && probe.Rise() == visualRise && probe.FullPicks() == 0);
	}
	assert(allocations == releases);
	{
		supported = false;
		BicycleGroundSurface::Probe probe(scene);
		assert(probe(0, 0, 24.5f, ground) && ground == visualRise && probe.FullPicks() == 1);
		supported = true;
	}
	{
		root.m_kWorldBound = nullptr;
		BicycleGroundSurface::Probe probe(scene);
		assert(probe(0, 0, 24.5f, ground) && ground == visualRise && probe.FullPicks() == 1);
		root.m_kWorldBound = &root.bound;
	}
	auto fallback = [&] {
		BicycleGroundSurface::Probe probe(scene);
		assert(probe(0, 0, 24.5f, ground) && ground == 0);
	};
	visualRise = -3;
	fallback();
	visualRise = 13;
	fallback();
	visualRise = 5;
	normalZ = 0.1f;
	fallback();
	normalZ = 1;
	meshHit = false;
	fallback();
	meshHit = true;
	hidden = true;
	fallback();
	hidden = false;
	int before = picks;
	ownerID = 0;
	fallback();
	ownerID = 42;
	motion = 1;
	fallback();
	motion = hkpMotion::kMotionType_FixedRigid;
	eligible = false;
	fallback();
	eligible = true;
	lookup = false;
	fallback();
	lookup = true;
	owner.reference = false;
	fallback();
	owner.reference = true;
	assert(picks == before);
	{
		BicycleGroundSurface::Probe probe(scene);
		assert(probe(0, 0, 2, ground) && ground == 0);
		collisionHit = false;
		assert(!probe(0, 0, 24.5f, ground));
		collisionHit = true;
	}
	before = allocations;
	{
		BicycleGroundSurface::Probe probe(scene);
		for (ownerID = 1; ownerID <= 100; ++ownerID) assert(probe(0, 0, 24.5f, ground));
	}
	assert(allocations - before == BicycleRoads::kCapacity + 4 && allocations == releases);
	ownerID = 42;
	BicycleRoads::nearby.ids[0] = 42;
	BicycleRoads::nearby.ids[1] = 43;
	BicycleRoads::nearby.count = 2;
	secondRoot.extraRise = 3;
	{
		BicycleGroundSurface::Probe probe(scene);
		ownerID = 0;
		assert(probe(0, 0, 24.5f, ground) && ground == 8);
		assert(probe.Candidates() == 2 && !probe.Limited());
		ownerID = 42;
		assert(probe(0, 0, 24.5f, ground) && ground == 8);
		assert(probe.Rise() == 8 && probe.Queries() == 4);
		secondRoot.extraRise = 10;
		assert(probe(0, 0, 24.5f, ground) && ground == 5);
		motion = 1;
		assert(probe(0, 0, 24.5f, ground) && ground == 0);
		motion = hkpMotion::kMotionType_FixedRigid;
	}
	BicycleRoads::nearby = {};
	secondRoot.extraRise = 0;
	for (roadSlope = -0.3f; roadSlope <= 0.3f; roadSlope += 0.1f) {
		Wheel wheels[2] = {{{43, 0, 24.58f + roadSlope * 43}, {0, 1, 0}, 24.5f, 3.322f, 1},
			{{-43, 0, 24.58f - roadSlope * 43}, {0, 1, 0}, 24.5f, 2.407f, 1}};
		BicycleGroundSurface::Probe surface(scene);
		auto fit = Resolve(wheels, 3, [&](float x, float y, float z, float& h) { return surface(x, y, z, h); });
		assert(fit.valid);
		for (auto wheel : wheels) {
			wheel.centre = Point(wheel.centre, fit);
			for (int i = -1000; i <= 1000; ++i) {
				float angle = i * 0.00157079633f;
				float x = wheel.centre.x + std::sin(angle) * wheel.radius;
				float z = wheel.centre.z - std::cos(angle) * wheel.radius;
				assert(z - (visualRise + roadSlope * x) > 0.07f);
			}
		}
		assert(surface.Queries() <= 156);
	}
	assert(allocations == releases);
	puts("PASS bicycle road surface: native pick contract, scoped reuse, candidate bound, terrain under roads, overlapping roads, collision-relative lift limit, dynamic/invalid fallbacks and slope tyre clearance");
}
