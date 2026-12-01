#include "../internal/prefix.h"
#include "../dynamics/GroundHitSelection.h"
#include "../dynamics/SuspensionContactShadow.h"
#include "../drivables/VehicleWater.h"
#include <cassert>
#include <cstdio>
#include <limits>

struct FixtureForm { UInt32 refID = 12; };
struct FixtureRef
{
	FixtureForm* baseForm = nullptr;
	UInt32 refID = 34;
	bool actor = false;
	bool IsActor() const { return actor; }
};
struct FixtureCell;
struct FixtureWorld
{
	FixtureCell* cell = nullptr;
	FixtureCell* GetCellAtPos(__m128) { return cell; }
};
struct FixtureCell
{
	enum { kState_Attached = 7 };
	FixtureWorld* worldSpace = nullptr;
	int loadingStage = kState_Attached;
};
struct FixtureTES
{
	static FixtureTES* GetSingleton();
};
static FixtureTES world;
static bool worldPresent = true;
FixtureTES* FixtureTES::GetSingleton() { return worldPresent ? &world : nullptr; }

static void __fastcall FakePickDataCtor(void*, void*);
static void __fastcall FakePickSetFrom(void*, void*, NiVector3*);
static void __fastcall FakePickSetTo(void*, void*, NiVector3*);
static void __fastcall FakePickSetFilter(void*, void*, UInt32);
static void __fastcall FakeAllRayHitCollectorCtor(void*, void*);
static void __fastcall FakePickSetCollector(void*, void*, void*);
static UInt8* __fastcall FakeTESCastPick(void*, void*, void*);
static void __fastcall FakeAllRayHitCollectorReset(void*, void*);
static UInt32 __fastcall FakeGetLandMaterial(void*, void*, NiVector3*);
static UInt32 __fastcall FakeGetShapeMaterial(void*, void*, SInt32);
static float FakeWaterHeight(FixtureTES*, const NiVector3*, FixtureCell*);
struct FixtureLandTexture { UInt32 refID = 0; unsigned char materialType = 0; };
static FixtureLandTexture landTexture;
static bool landPresent = true;
static FixtureLandTexture* FakeLandTexture(UInt8*, NiVector3*) { return landPresent ? &landTexture : nullptr; }
namespace Drivables
{
	FixtureRef* HkWorldObjGetParentRef(UInt8*);
	FixtureRef* SceneNodeGetParentRef(UInt8*);
}
static FixtureRef* FakeCdBodyParentRef(UInt8*);
static FixtureRef* FakeNodeParentRef(UInt8*);

//production layouts and query bodies; only native boundaries are substituted
#include <SceneQueries.inc>
namespace Q = Drivables::SceneQueries;
static FixtureForm base;
static FixtureRef owner { &base };
static bool ownerPresent = true;
static alignas(16) UInt8 rigid[sizeof(hkpRigidBody)] = {};
static UInt8 shape[16] = {};
static Q::GroundRayHit hits[80];
static int count = 1, casts = 0, resets = 0, constructors = 0, materials = 0, owners = 0;
static bool budget = false, nested = false, malformed = false, spill = false;
static bool nestedRejected = false, resetSkipped = false;
static bool nestedSupport = false, supportNestedRejected = false, rayScene = false;
static NiVector3 sceneFrom, sceneTo;
struct BodyOwner {
	UInt8* body;
	FixtureRef* ref;
};
static BodyOwner bodyOwners[8] = {};
static NiVector3 from, to, materialPosition;
static UInt32 filter = 0;
static SInt32 materialKey = -1;
static float waterHeight = 42;
static int waterCalls = 0;

FixtureRef* Drivables::HkWorldObjGetParentRef(UInt8* body)
{
	++owners;
	for (const auto& entry : bodyOwners)
		if (entry.body == body) return entry.ref;
	return ownerPresent ? &owner : nullptr;
}
FixtureRef* Drivables::SceneNodeGetParentRef(UInt8*) { return ownerPresent ? &owner : nullptr; }
static FixtureRef* FakeCdBodyParentRef(UInt8*)
{
	++owners;
	return ownerPresent ? &owner : nullptr;
}
static FixtureRef* FakeNodeParentRef(UInt8*) { return ownerPresent ? &owner : nullptr; }
static void __fastcall FakePickDataCtor(void* memory, void*)
{
	std::memset(memory, 0, sizeof(bhkPickData));
}
static void __fastcall FakePickSetFrom(void* memory, void*, NiVector3* value)
{
	from = *value;
	std::memcpy(((bhkPickData*)memory)->input, value, sizeof(*value));
}
static void __fastcall FakePickSetTo(void* memory, void*, NiVector3* value)
{
	to = *value;
	std::memcpy(((bhkPickData*)memory)->input + 0x10, value, sizeof(*value));
}
static void __fastcall FakePickSetFilter(void*, void*, UInt32 value) { filter = value; }
static void __fastcall FakeAllRayHitCollectorReset(void* memory, void*)
{
	++resets;
	auto& collector = *(Q::AllRayHitCollectorView*)memory;
	collector.count = 0;
	collector.earlyOutFraction = 1;
}
static void __fastcall FakeAllRayHitCollectorCtor(void* memory, void*)
{
	++constructors;
	auto& collector = *(Q::AllRayHitCollectorView*)memory;
	collector.data = (Q::GroundRayHit*)((UInt8*)memory + 0x20);
	collector.capacity = 0x80000008;
	FakeAllRayHitCollectorReset(memory, nullptr);
}
static void __fastcall FakePickSetCollector(void* memory, void*, void* collector)
{
	auto& pick = *(bhkPickData*)memory;
	pick.allRayCollector = collector;
	pick.rayCollector = nullptr;
}
static void CastScene(bhkPickData& pick)
{
	static Q::GroundRayHit collected[80];
	std::memcpy(&from, pick.input, sizeof(from));
	std::memcpy(&to, pick.input + 0x10, sizeof(to));
	float start = (from.z - sceneFrom.z) / (sceneTo.z - sceneFrom.z);
	float end = (to.z - sceneFrom.z) / (sceneTo.z - sceneFrom.z);
	int found = 0;
	pick.fraction = 1;
	for (int i = 0; i < count; ++i) {
		auto hit = hits[i];
		hit.fraction = (hit.fraction - start) / (end - start);
		if (hit.fraction < 0 || hit.fraction > 1) continue;
		collected[found++] = hit;
		if (!pick.rootCollidable || hit.fraction < pick.fraction) {
			pick.rootCollidable = hit.rootCdBody;
			pick.fraction = hit.fraction;
			pick.normal = hit.normal;
			std::memcpy(pick.shapeKeys, hit.shapeKeys, sizeof(pick.shapeKeys));
		}
	}
	if (pick.allRayCollector) {
		auto& collector = *(Q::AllRayHitCollectorView*)pick.allRayCollector;
		collector.data = collected;
		collector.capacity = 80;
		collector.count = found;
	}
}
static UInt8* __fastcall FakeTESCastPick(void*, void*, void* memory)
{
	++casts;
	auto& pick = *(bhkPickData*)memory;
	pick.budgetExceeded = budget;
	if (nested) {
		nested = false;
		float z = 0;
		Drivables::GroundContactTrace trace;
		nestedRejected = !Q::ProbeGroundSelected({}, {{0, 0, 0}, 37},
			{&z, nullptr, nullptr, nullptr, nullptr, nullptr, &trace}) && trace.busy == 1;
		int before = resets;
		Q::Reset();
		resetSkipped = resets == before;
	}
	if (nestedSupport) {
		nestedSupport = false;
		float fraction = 1;
		bool complete = true;
		supportNestedRejected = !Q::ProbeSupportRay({}, {{0, 0, 1}, {0, 0, -1}, 37},
									{&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete})
			&& !complete;
	}
	if (rayScene) {
		CastScene(pick);
		return nullptr;
	}
	if (pick.allRayCollector) {
		auto& collector = *(Q::AllRayHitCollectorView*)pick.allRayCollector;
		if (spill) { collector.data = hits; collector.capacity = 80; }
		else if (count > 0 && count <= 8) std::memcpy(collector.data, hits, count * sizeof(hits[0]));
		collector.count = count;
		if (malformed) collector.data = nullptr;
	} else if (count > 0) {
		pick.rootCollidable = hits[0].rootCdBody;
		pick.fraction = hits[0].fraction;
		pick.normal = hits[0].normal;
		std::memcpy(pick.shapeKeys, hits[0].shapeKeys, sizeof(pick.shapeKeys));
	}
	return nullptr;
}
static UInt32 __fastcall FakeGetLandMaterial(void*, void*, NiVector3* position)
{
	++materials; materialPosition = *position; return 7;
}
static UInt32 __fastcall FakeGetShapeMaterial(void*, void*, SInt32 key)
{
	++materials; materialKey = key; return 9;
}
static float FakeWaterHeight(FixtureTES*, const NiVector3*, FixtureCell*)
{
	++waterCalls; return waterHeight;
}
static bool IsVehicle(FixtureForm* form) { return form == &base; }
static void Seed()
{
	std::memset(hits, 0, sizeof(hits));
	hits[0].normal.z = 1;
	hits[0].fraction = .5f;
	hits[0].rootCdBody = (hkCdBody*)(rigid + 0x10);
	for (auto& key : hits[0].shapeKeys) key = -1;
	*(UInt32*)(rigid + 0x2C) = LAYER_STATIC;
	rigid[0x28] = 1;
	rigid[0xE8] = hkpMotion::kMotionType_FixedRigid;
	*(UInt8**)(rigid + 0x10) = shape;
	*(UInt8**)(shape + 8) = shape;
}

static void TestSupportRays()
{
	Seed();
	alignas(16) UInt8 road[sizeof(hkpRigidBody)], land[sizeof(hkpRigidBody)], actorBody[sizeof(hkpRigidBody)];
	for (auto* body : {road, land, actorBody}) std::memcpy(body, rigid, sizeof(rigid));
	*(UInt32*)(land + 0x2C) = (1u << 16) | LAYER_TERRAIN;
	actorBody[0xE8] = hkpMotion::kMotionType_Dynamic;
	FixtureRef roadRef{&base, 100, false}, actorRef{&base, 200, true};
	bodyOwners[0] = {road, &roadRef};
	bodyOwners[1] = {land, nullptr};
	bodyOwners[2] = {actorBody, &actorRef};
	Q::Context context{rigid};
	float fraction = 1;
	bool complete = false, support = false;
	UInt32 actor = 0, ref = 0;
	UInt8* body = nullptr;
	NiVector3 normal;
	FixtureRef* hitOwner = nullptr;
	int material = -1;
	Q::RayOutputs output{&fraction, &actor, &hitOwner, &material, &body, &normal, &complete, &support, &ref};
	Q::RayRequest request{{348827.96875f, 323503.4375f, 12711.19043f},
		{348828.125f, 323502.28125f, 12594.80664f}, 37};
	sceneFrom = request.from;
	sceneTo = request.to;
	rayScene = true;
	auto put = [&](int i, UInt8* target, float f) {
		hits[i] = hits[0];
		hits[i].rootCdBody = (hkCdBody*)(target + 0x10);
		hits[i].fraction = f;
		hits[i].shapeKeys[0] = i;
	};
	put(0, rigid, .28f);
	put(1, road, .285f);
	put(2, land, .34f);
	count = 3;
	assert(Q::ProbeRay(context, request, output) && body == land && std::fabs(fraction - .34f) < .0001f);
	for (float tilt : {0.f, .01f, .25f, .75f}) {
		request.to.x = request.from.x + 116 * tilt;
		request.to.y = request.from.y - 50 * tilt;
		sceneTo = request.to;
		for (float gap : {0.f, .0001f, .001f, .005f, .009f}) {
			hits[1].fraction = hits[0].fraction + gap;
			int before = casts;
			assert(Q::ProbeSupportRay(context, request, output));
			assert(complete && support && body == road && ref == 100 && actor == 0 && hitOwner == &roadRef);
			assert(std::fabs(fraction - hits[1].fraction) < 1e-6f && material == 9 && materialKey == 1);
			assert(casts == before + 1 && from.x == request.from.x && from.y == request.from.y && from.z == request.from.z);
			assert(to.x == request.to.x && to.y == request.to.y && to.z == request.to.z && filter == 37);
		}
	}
	puts("PASS thin asphalt behind the hull: old query selects lower terrain, full-segment query preserves tilted road hits");
	for (int i = 0; i < 12; ++i) put(i, rigid, .02f * i);
	put(12, road, .285f);
	put(13, land, .34f);
	count = 14;
	assert(Q::ProbeSupportRay(context, request, output) && body == road && fraction == .285f);
	std::swap(hits[0], hits[12]);
	std::swap(hits[1], hits[13]);
	assert(Q::ProbeSupportRay(context, request, output) && body == road && fraction == .285f);
	puts("PASS unordered native hits, more than eight excluded faces and collector growth");
	Seed();
	put(0, actorBody, .25f);
	put(1, road, .285f);
	put(2, land, .34f);
	count = 3;
	assert(Q::ProbeSupportRay(context, request, output) && actor == 200 && !support);
	request.ignoreActors = true;
	assert(Q::ProbeSupportRay(context, request, output) && body == road && actor == 0);
	request.ignoreActors = false;
	request.ignoreA = 200;
	assert(Q::ProbeSupportRay(context, request, output) && body == road);
	request.ignoreB = 100;
	assert(Q::ProbeSupportRay(context, request, output) && body == land && !hitOwner && ref == 0 && material == 7);
	request.ignoreA = request.ignoreB = 0;
	context.looseBody = [](UInt8*, FixtureRef* ref) {
		return ref == &owner || (ref && ref->refID == 200);
	};
	assert(Q::ProbeSupportRay(context, request, output) && body == road);
	context.looseBody = nullptr;
	hits[0].rootCdBody = (hkCdBody*)(rigid + 0x10);
	request.skipDriveBody = false;
	assert(Q::ProbeSupportRay(context, request, output) && body == rigid);
	request.skipDriveBody = true;
	hits[1].normal = {0, 0, -1, 0};
	assert(Q::ProbeSupportRay(context, request, output) && support && normal.z == -1);
	context.up = NiVector3(1, 0, 0);
	hits[1].normal = {-1, 0, 0, 0};
	assert(Q::ProbeSupportRay(context, request, output) && !support);
	request.to.x = request.from.x - 100;
	sceneTo = request.to;
	assert(Q::ProbeSupportRay(context, request, output) && support);
	context.up = NiVector3(0, 0, 1);
	hits[1].normal = {0, 0, 1, 0};
	puts("PASS actor obstruction, explicit exclusions, loose bodies, terrain ownership and support-relative face normals");
	nested = nestedSupport = true;
	assert(Q::ProbeSupportRay(context, request, output) && body == road && nestedRejected && supportNestedRejected && resetSkipped);
	context.looseBody = [](UInt8*, FixtureRef*) {
		float f = 1;
		bool done = true;
		assert(!Q::ProbeSupportRay({}, {{0, 0, 1}, {0, 0, -1}, 37},
				   {&f, nullptr, nullptr, nullptr, nullptr, nullptr, &done})
			&& !done);
		int before = resets;
		Q::Reset();
		assert(resets == before);
		return false;
	};
	assert(Q::ProbeSupportRay(context, request, output) && body == road);
	context.looseBody = nullptr;
	budget = true;
	assert(!Q::ProbeSupportRay(context, request, output) && !complete && !support && !body && !hitOwner && !actor && !ref && material == -1);
	budget = false;
	assert(Q::ProbeSupportRay(context, request, output) && complete);
	count = 0;
	assert(!Q::ProbeSupportRay(context, request, output) && complete && !body);
	rayScene = false;
	for (int badCount : {-1, 4097, 81}) {
		count = badCount;
		assert(!Q::ProbeSupportRay(context, request, output) && !complete);
	}
	count = 1;
	Seed();
	context.driveBody = nullptr;
	for (float badFraction : {-.01f, 1.01f, std::numeric_limits<float>::quiet_NaN()}) {
		hits[0].fraction = badFraction;
		assert(!Q::ProbeSupportRay(context, request, output) && complete);
	}
	hits[0].fraction = 1;
	assert(Q::ProbeSupportRay(context, request, output) && complete && fraction == 1);
	worldPresent = false;
	assert(!Q::ProbeSupportRay(context, request, output) && !complete);
	worldPresent = true;
	puts("PASS nested ground/support casts, reset inside callbacks, incomplete budgets, malformed results and guard release");
	for (auto& entry : bodyOwners) entry = {};
	Seed();
}

int main()
{
	Seed();
	float z = 999;
	int material = 123;
	Drivables::GroundContactTrace trace;
	Q::Context context {nullptr, 42, IsVehicle};
	Q::GroundRequest request {{10, 20, 300}, 37};
	Q::GroundOutputs output {&z, nullptr, nullptr, nullptr, nullptr, nullptr, &trace};
	assert(Q::ProbeGroundSelected(context, request, output));
	assert(z == 185 && from.z == 420 && to.z == -50 && filter == 37);
	assert(constructors == 1 && casts == 1 && materials == 0);
	assert(trace.valid && trace.frame == 42 && trace.ownerRefID == 34 && trace.material == -1);
	Q::ResolveGroundTraceMaterial(trace);
	assert(trace.material == 9 && materials == 1 && materialKey == -1);
	Q::ResolveGroundTraceMaterial(trace); assert(materials == 1);
	puts("PASS ground geometry, native setup, trace identity and lazy material lookup");
	ownerPresent = false;
	*(UInt32*)(rigid + 0x2C) = LAYER_TERRAIN;
	FixtureRef horse, player;
	for (auto* a : {static_cast<FixtureRef*>(nullptr), &horse})
		for (auto* b : {static_cast<FixtureRef*>(nullptr), &player}) {
			request.ignoreA = a; request.ignoreB = b;
			assert(Q::ProbeGroundSelected(context, request, output));
			assert(trace.valid && !trace.ownerRefID && !trace.selfRejected && z == 185);
		}
	ownerPresent = true;
	request.ignoreA = &owner; request.ignoreB = nullptr;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.selfRejected == 1);
	request.ignoreA = nullptr; request.ignoreB = &owner;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.selfRejected == 1);
	request.ignoreB = nullptr;
	*(UInt32*)(rigid + 0x2C) = LAYER_STATIC;
	puts("PASS ownerless terrain with zero, one and two ignored references");
	count = 0; z = 999; output.material = &material;
	assert(!Q::ProbeGroundSelected(context, request, output) && z == 999 && material == 123 && !trace.valid);
	budget = true;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.budget == 1);
	budget = false;
	for (int invalid : {-1, 9, 4097}) {
		count = invalid;
		assert(!Q::ProbeGroundSelected(context, request, output) && trace.invalid == 1);
	}
	puts("PASS misses, budget exhaustion and malformed native counts");
	count = 1; context.driveBody = rigid;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.selfRejected == 1);
	context.driveBody = nullptr; owner.actor = true;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.actorRejected == 1);
	owner.actor = false;
	Drivables::GroundProbePolicy policy; policy.visualWheelSupport = true; policy.axleZ = 300;
	request.policy = &policy;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.foreignVehicleRejected == 1);
	context.isVehicleBase = nullptr; policy.axleZ = 100;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.aboveAxleRejected == 1);
	policy.visualWheelSupport = false; policy.axleSupport = true; policy.axleZ = 300;
	context.isVehicleBase = [](FixtureForm*) { return true; };
	assert(Q::ProbeGroundSelected(context, request, output) && z == 185);
	policy.axleZ = 100;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.aboveAxleRejected == 1);
	policy.axleSupport = false; policy.suspensionShadow = true; policy.axleZ = 300;
	rigid[0xE8] = hkpMotion::kMotionType_Dynamic;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.dynamicRejected == 1);
	Seed(); request.policy = nullptr;
	puts("PASS self, actor, vehicle, above-axle and dynamic-support rejection");
	nested = true;
	assert(Q::ProbeGroundSelected(context, request, output) && nestedRejected && resetSkipped);
	assert(Q::ProbeGroundSelected(context, request, output));
	assert(constructors == 1);
	auto saved = Q::Stats(); auto rejects = Q::RejectCount();
	Q::ResetStats(); Q::ResetRejectCount(); Q::RestoreTelemetry(saved, rejects);
	assert(Q::Stats().accepted == saved.accepted && Q::RejectCount() == rejects);
	puts("PASS nested-query guard, reset during cast, guard release and telemetry restore");
	*(UInt32*)(rigid + 0x2C) = (1u << 16) | LAYER_TERRAIN;
	assert(Q::ProbeGroundSelected(context, request, output) && material == 7 && materialPosition.z == z);
	Seed(); hits[0].shapeKeys[0] = 3; hits[0].shapeKeys[1] = 17;
	assert(Q::ProbeGroundSelected(context, request, output) && materialKey == 17);
	puts("PASS land-material selection and last valid native shape key");
	bool known = true; output.materialKnown = &known;
	assert(Q::ProbeGroundSelected(context, request, output) && known && material == 9);
	*(UInt8**)(shape + 8) = nullptr;
	assert(Q::ProbeGroundSelected(context, request, output) && !known && material == 2);
	Seed(); *(UInt32*)(rigid + 0x2C) = (1u << 16) | LAYER_TERRAIN;
	landTexture.materialType = 2;
	assert(Q::ProbeGroundSelected(context, request, output) && known && material == 2);
	landPresent = false;
	assert(Q::ProbeGroundSelected(context, request, output) && !known && material == -1);
	landPresent = true; landTexture.materialType = 255;
	assert(Q::ProbeGroundSelected(context, request, output) && !known);
	count = 0; known = true;
	assert(!Q::ProbeGroundSelected(context, request, output) && !known);
	count = 1; output.materialKnown = nullptr; Seed();
	puts("PASS strict material provenance rejects missing wrapper, missing land texture, invalid material and misses");
	UInt32 terrainID = 123; output.landTextureID = &terrainID;
	assert(Q::ProbeGroundSelected(context, request, output) && terrainID == 0);
	*(UInt32*)(rigid + 0x2C) = (1u << 16) | LAYER_TERRAIN;
	landTexture.refID = 0x00143ABF; landTexture.materialType = 2;
	assert(Q::ProbeGroundSelected(context, request, output) && terrainID == landTexture.refID && material == 2);
	output.material = nullptr;
	assert(Q::ProbeGroundSelected(context, request, output) && terrainID == landTexture.refID);
	landPresent = false;
	assert(Q::ProbeGroundSelected(context, request, output) && terrainID == 0);
	output.material = &material;
	assert(Q::ProbeGroundSelected(context, request, output) && material == 2);
	output.materialKnown = &known;
	assert(Q::ProbeGroundSelected(context, request, output) && terrainID == 0 && material == -1 && !known);
	landPresent = true; count = 0; terrainID = 123;
	assert(!Q::ProbeGroundSelected(context, request, output) && terrainID == 0);
	count = 1; Seed(); policy = {}; request.policy = &policy;
	*(UInt32*)(rigid + 0x2C) = LAYER_WATER;
	assert(Q::ProbeGroundSelected(context, request, output));
	policy.ignoreWater = true;
	assert(!Q::ProbeGroundSelected(context, request, output) && terrainID == 0);
	alignas(16) UInt8 bed[sizeof(hkpRigidBody)]; std::memcpy(bed, rigid, sizeof(bed));
	*(UInt32*)(bed + 0x2C) = (1u << 16) | LAYER_TERRAIN;
	hits[1] = hits[0]; hits[1].rootCdBody = (hkCdBody*)(bed + 0x10); hits[1].fraction = .75f; count = 2;
	assert(Q::ProbeGroundSelected(context, request, output) && terrainID == landTexture.refID && trace.fraction == .75f);
	count = 1;
	Seed(); policy = {}; request.policy = nullptr; output.materialKnown = nullptr; output.landTextureID = nullptr;
	puts("PASS selected terrain ID, ID-only lookup, shape/miss clearing, legacy fallback and optional solid-ground filter");

	{
		alignas(16) UInt8 ground[sizeof(hkpRigidBody)]; std::memcpy(ground, rigid, sizeof(ground));
		hits[1] = hits[0]; hits[1].rootCdBody = (hkCdBody*)(ground + 0x10); hits[1].fraction = .75f; count = 2;
		context.looseBody = [](UInt8* body, FixtureRef*) { return body == rigid; };
		assert(Q::ProbeGroundSelected(context, request, output) && trace.fraction == .75f && trace.dynamicRejected == 1);
		count = 1;
		assert(!Q::ProbeGroundSelected(context, request, output) && trace.dynamicRejected == 1);
		static int passes; passes = 0;
		context.looseBody = [](UInt8*, FixtureRef*) { return ++passes == 1; };
		float fraction = 0; int before = casts;
		assert(Q::ProbeRay(context, {{0,0,0}, {100,0,0}, 37}, {&fraction}));
		assert(casts == before + 2 && std::fabs(fraction - .755f) < 1e-5f);
		context.looseBody = [](UInt8*, FixtureRef*) { return true; };
		before = casts;
		assert(!Q::ProbeRay(context, {{0,0,0}, {100,0,0}, 37}, {&fraction}) && casts == before + 8);
		context.looseBody = nullptr; Seed(); count = 1;
		puts("PASS loose bodies are rejected as ground and seen through by rays, passes are bounded");
	}
	float fraction = 0;
	int beforeOwners = owners, beforeMaterials = materials;
	assert(Q::ProbeRay(context, {{0,0,0}, {100,0,0}, 37}, {&fraction}));
	assert(fraction == .5f && owners == beforeOwners && materials == beforeMaterials);
	puts("PASS closest-ray optional outputs avoid owner and material calls");
	FixtureCell cell; float water = 0;
	assert(Q::ProbeWaterHeight({0,0,0}, &cell, water) && water == 42 && waterCalls == 1);
	cell.loadingStage = 0;
	assert(!Q::ProbeWaterHeight({0,0,0}, &cell, water) && water == -FLT_MAX && waterCalls == 1);
	cell.loadingStage = FixtureCell::kState_Attached; waterHeight = -FLT_MAX;
	assert(!Q::ProbeWaterHeight({0,0,0}, &cell, water));
	puts("PASS water attachment and native sentinel contract");
	TestSupportRays();
	spill = true; count = 80;
	for (auto& hit : hits) hit = hits[0];
	assert(Q::ProbeGroundSelected(context, request, output) && trace.candidates == 80);
	Q::Reset(); assert(Q::s_groundCollector.data == hits && Q::s_groundCollector.capacity == 80);
	malformed = true; count = 1;
	assert(!Q::ProbeGroundSelected(context, request, output) && trace.invalid == 1);
	puts("PASS spilled native array survives reset and null hit storage is rejected");
	return 0;
}
