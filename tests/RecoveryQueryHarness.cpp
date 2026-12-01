#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <algorithm>
#include "../dynamics/FlightShellTypes.h"
#include "../dynamics/LandingFootprint.h"
#include "../dynamics/LooseBody.h"
//the release win32 build asserts native layout; this host harness tests collector decisions
#define static_assert(...)
#include "../drivables/FlightQuery.h"
#undef static_assert

using UInt8 = std::uint8_t;
using SInt8 = std::int8_t;
using UInt16 = std::uint16_t;
using UInt32 = std::uint32_t;
struct TESObjectREFR
{
	UInt32 refID = 0;
	TESObjectREFR* baseForm = nullptr;
	bool actor = false;
	bool IsActor() const { return actor; }
};
struct hkpMotion { enum { kMotionType_KeyframedRigid = 4, kMotionType_FixedRigid = 5 }; };
#include "RecoveryLayers.inc"
static TESObjectREFR* hitRef = nullptr;
namespace Drivables
{
	constexpr UInt32 kFunc_CdBodyRoot = 0x624020;
	static TESObjectREFR* HkWorldObjGetParentRef(UInt8*) { return hitRef; }
	namespace SeatOccupancy {
		static bool IsSeatedOccupant(UInt32 id) { return id == 99; }
	}
	static bool IsRegisteredVehicleActor(TESObjectREFR*) { return false; }
	namespace OneBody { static bool IsHull(UInt32 id) { return id == 50; } }
	namespace TyreContactPartners { static bool Ignores(const void*, const void*, const void*) { return false; } }
	namespace RaceActorCollision {
		static bool active = false;
		static bool Ignores(UInt32, TESObjectREFR*) { return active; }
	}
}
static bool IsParkedHullRefID(UInt32) { return false; }
template<class T> static T ThisCall(UInt32, void* p) { return (T)p; }
static bool AnomalyWindow() { return false; }
template<class... T> static void Log(const char*, T...) {}
#define _finite std::isfinite
#include "RecoveryCollector.inc"

static unsigned failures = 0;
static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) ++failures;
}

int main()
{
	alignas(16) UInt8 worldObject[0x200] = {};
	UInt8 self[0x50] = {};
	UInt8* root = worldObject + 0x10;
	root[0x10] = (UInt8)-0x10;
	root[0x18] = 1;
	UInt32 filter = (2u << 16) | 1;
	std::memcpy(root + 0x1C, &filter, sizeof(filter));
	worldObject[0xE8] = 1;
	FlightQuery::Params params;
	FlightQuery::HkCdPointView hit = {};
	hit.cdBodyA = self; hit.cdBodyB = root;
	hit.normal[2] = 1;
	hit.fraction = -0.02f;
	UInt16 sourceGroup = 1;
	auto classify = [&](bool strict, bool start = true) {
		params.strictRecovery = strict;
		FlightQuery::FixedCollector c = {};
		c.params = &params; c.selfCollidable = self; c.sourceGroup = sourceGroup;
		c.sourceRefID = 10; c.startTrack = start;
		c.kind = FlightShell::kCastOverlapVerify;
		c.earlyOut = std::numeric_limits<float>::max();
		c.obstructionFrac = c.supportFrac = 1;
		c.Classify(hit);
		return c;
	};
	Check(!classify(false).startOverlap, "ordinary flight still ignores penetrating dynamic clutter");
	Check(classify(true).startOverlap, "manual placement rejects penetrating clutter");
	worldObject[0xE8] = 5;
	Check(!classify(false).startOverlap && classify(true).startOverlap,
		"manual placement rejects even shallow floor penetration without changing flight tolerance");
	params.supportMinNormalZ = 0.81915204f;
	auto floorAndWall = classify(true);
	hit.fraction = -0.001f; hit.normal[0] = 1; hit.normal[2] = 0;
	floorAndWall.Classify(hit);
	Check(floorAndWall.supportNormal[2] == 1
		&& (floorAndWall.rejectMask & FlightShell::kReject_SteepNormal),
		"all start contacts are checked for lift safety, not only the deepest floor contact");
	Check(!(classify(false).rejectMask & FlightShell::kReject_SteepNormal),
		"ordinary flight retains its existing start-contact classification");
	hit.normal[0] = 0; hit.normal[2] = 1;
	hit.fraction = 0.1f;
	Check(!classify(true).startOverlap, "separated support is not an overlap");
	Check(classify(true, false).hasObstruction, "swept contacts remain obstructions");
	hit.fraction = -1;
	TESObjectREFR actor; actor.refID = 20; actor.actor = true; hitRef = &actor;
	Check(classify(true).trafficVeto, "live actor vetoes placement");
	Drivables::RaceActorCollision::active = true;
	Check(!classify(false).trafficVeto && classify(true).trafficVeto,
		"racing passes through living obstacles but recovery still rejects occupied placements");
	Drivables::RaceActorCollision::active = false;
	actor.refID = 50;
	actor.actor = false; worldObject[0xE8] = 1;
	Check(classify(true).startOverlap, "vehicle obstruction vetoes placement without a fleet scan");
	params.excludeRefID[0] = 50;
	Check(!classify(true).trafficVeto && !classify(true).startOverlap, "own vehicle excluded before overlap classification");
	sourceGroup = 0;
	filter = 1;
	std::memcpy(root + 0x1C, &filter, sizeof(filter));
	worldObject[0xE8] = hkpMotion::kMotionType_KeyframedRigid;
	Check(!classify(true).trafficVeto && !classify(true).startOverlap,
		"parked group-zero hull still excludes itself by ref");
	actor.refID = 51;
	Check(classify(true).startOverlap, "parked group-zero hull still rejects another obstruction");
	sourceGroup = 1;
	params.excludeRefID[0] = 0;
	actor.refID = 99; actor.actor = true;
	Check(!classify(false).trafficVeto && classify(true).trafficVeto,
		"walking passenger is an obstacle for recovery, not an automatic self exemption");
	hitRef = nullptr; root[0x18] = 0; worldObject[0x28] = 0;
	Check(!classify(false).startOverlap && classify(true).startOverlap,
		"unresolved non-entity fails closed only for recovery");
	hit.fraction = std::numeric_limits<float>::quiet_NaN();
	Check((classify(true).rejectMask & FlightShell::kReject_NonFinite) != 0,
		"malformed native contact is surfaced to the fail-closed caller");
	params.driveSurface=true; params.driveDirection={40,0,0};
	root[0x18]=1; worldObject[0xE8]=5; hit.normal[0]=0; hit.normal[2]=1; hit.fraction=0;
	auto driving=classify(false,false);
	Check(!driving.hasObstruction && driving.earlyOut>1,"road support cannot prune the wall behind it");
	hit.normal[0]=-1; hit.normal[2]=0; hit.fraction=.6f;
	driving.Classify(hit);
	Check(driving.hasObstruction && driving.obstructionFrac==.6f,"driving cast keeps the later wall contact");
	hit.fraction=-.1f;
	Check(classify(false).startOverlap,"driving into an existing wall remains blocked");
	hit.normal[0]=1;
	Check(!classify(false).startOverlap,"driving away from an existing wall can separate");
	hit.fraction=0;
	Check(!classify(false,false).hasObstruction,"separating touch does not veto the escape cast");
	params.driveYaw=1; hit.pos[1]=10;
	Check(classify(false,false).hasObstruction,"turning corner into a wall is not a separating touch");
	params.driveYaw=-1;
	Check(!classify(false,false).hasObstruction,"turning corner away from a wall can separate");
	params.driveYaw=0; hit.pos[1]=0;
	hit.normal[0]=0; hit.normal[1]=1;
	Check(classify(false,false).hasObstruction,"parallel wall contact is not mistaken for separation");
	hitRef=&actor; actor.refID=99; actor.actor=true; worldObject[0xE8]=1;
	Check(classify(false,false).trafficVeto,"walking passenger remains traffic for car escape");
	actor.actor=false; actor.refID=71; hit.fraction=-.1f;
	auto prop=classify(false);
	Check(prop.startOverlap && prop.startRefID==71,"drive start overlap retains movable prop identity");
	hit.fraction=.4f;
	prop=classify(false,false);
	Check(prop.hasObstruction && prop.obstructionRefID==71,"drive sweep retains scenery identity for force assessment");
	params.excludeRefID[2]=71;
	Check(!classify(false,false).hasObstruction,"shove target's mounted driver can be excluded separately");
	params.excludeRefID[2]=72;
	Check(classify(false,false).hasObstruction,"third exclusion does not hide unrelated obstacles");
	params.excludeRefID[2]=0;
	hit.pos[0]=std::numeric_limits<float>::quiet_NaN();
	Check(classify(false,false).rejectMask & FlightShell::kReject_NonFinite,"invalid contact position cannot grant rotational clearance");
	hit.pos[0]=0;
	hitRef=nullptr; worldObject[0xE8]=5; hit.normal[1]=0; hit.normal[2]=1; hit.fraction=-4;
	params.driveMargin=45;
	Check(!classify(false).startOverlap,"padded driving hull can overlap its road support on a bank");
	params.driveMargin=0;
	hitRef=nullptr; root[0x18]=0; worldObject[0x28]=0; hit.fraction=.2f;
	prop=classify(false,false);
	Check(prop.hasObstruction && prop.obstructionFrac==.2f && prop.earlyOut==.2f,"unknown drive-cast body retains its actual blocking distance");
	worldObject[0x28]=2; prop=classify(false,false);
	Check(prop.hasObstruction && prop.obstructionFrac==.2f,"unknown phantom retains its actual blocking distance");
	root[0x18]=1; worldObject[0xE8]=5; hit.normal[1]=0; hit.normal[2]=1; hit.fraction=-.02f;
	Check(classify(true).startOverlap,"strict placement remains strict when drive mode is also set");
	//a planner pose guesses its own height, so the surface under it cannot be a wall at any
	//angle. the landscape carries no reference, placed scenery does
	root[0x18]=1; worldObject[0xE8]=5; hit.normal[0]=.9f; hit.normal[1]=0; hit.normal[2]=.3f;
	hit.fraction=.4f; hitRef=nullptr;
	Check(classify(false,false).hasObstruction,"a steep unnamed contact still blocks an ordinary drive cast");
	params.predictedPose=true;
	Check(!classify(false,false).hasObstruction,"a predicted pose drives over the landscape at any angle");
	hit.fraction=-.1f;
	Check(!classify(false).startOverlap,"a predicted pose inside the landscape is not an overlap");
	hitRef=&actor; actor.refID=71; actor.actor=false; hit.fraction=.4f;
	auto named=classify(false,false);
	Check(named.hasObstruction && named.obstructionRefID==71,"placed scenery still blocks a predicted pose");
	params.predictedPose=false;
	params = {};
	params.strictRecovery = true;
	params.recoveryEscape = true;
	params.recoveryDirection = {1,0,0};
	hitRef = nullptr; root[0x18] = 1; worldObject[0xE8] = 5;
	hit.cdBodyA = self; hit.cdBodyB = root;
	hit.normal[0] = 1; hit.normal[1] = 0; hit.normal[2] = 0; hit.fraction = -.2f;
	auto escape = [&](bool start) {
		FlightQuery::FixedCollector c = {};
		c.params=&params; c.selfCollidable=self; c.sourceGroup=1; c.sourceRefID=10;
		c.startTrack=start; c.kind=FlightShell::kCastRouteSegment;
		c.earlyOut=std::numeric_limits<float>::max(); c.obstructionFrac=c.supportFrac=1;
		c.Classify(hit); return c;
	};
	Check(!escape(true).startOverlap, "recovery can separate from a fixed existing penetration");
	Check(classify(true).startOverlap, "destination overlap check cannot inherit the departure exemption");
	hit.normal[0]=-1;
	Check(escape(true).startOverlap, "recovery moving deeper into a fixed wall remains blocked");
	hit.normal[0]=0; hit.normal[1]=1;
	Check(escape(true).startOverlap, "parallel motion cannot excuse a penetrating wall");
	hit.normal[1]=0; hit.normal[2]=1;
	Check(escape(true).startOverlap, "parallel motion cannot excuse penetrating ground");
	hit.fraction=0;
	auto road=escape(false);
	Check(!road.hasObstruction && road.earlyOut>1, "existing tangential floor touch does not prune later obstacles");
	hit.normal[0]=-1; hit.normal[2]=0; hit.fraction=.6f;
	road.Classify(hit);
	Check(road.hasObstruction && road.obstructionFrac==.6f, "escape collector retains a later wall behind the starting floor");
	hit.normal[0]=1; hit.fraction=.3f;
	Check(escape(false).hasObstruction, "outward normal at a new distant contact is not a start exemption");
	hit.fraction=0;
	Check(!escape(false).hasObstruction, "separating zero-fraction contact allows the sweep to proceed");
	worldObject[0xE8]=1; hit.fraction=-.1f;
	Check(escape(true).startOverlap, "moving clutter cannot be ignored during recovery separation");
	worldObject[0xE8]=4;
	Check(escape(true).startOverlap, "parked keyframed vehicles cannot be ignored during recovery separation");
	worldObject[0xE8]=5; hitRef=&actor; actor.actor=true; actor.refID=20;
	Check(escape(true).trafficVeto && escape(true).startOverlap, "actor remains a veto even with a separating normal");
	hitRef=nullptr; root[0x18]=0; worldObject[0x28]=0;
	Check(escape(true).startOverlap, "unresolved body cannot grant an escape exemption");
	root[0x18]=1; hit.normal[0]=100;
	Check(escape(true).startOverlap, "non-unit contact normal cannot grant separation");
	hit.normal[0]=-1; hit.cdBodyA=root; hit.cdBodyB=self;
	Check(!escape(true).startOverlap, "native swapped-body normal is oriented before separation is tested");
	hit.normal[0]=1;
	Check(escape(true).startOverlap, "swapped-body contact still blocks movement into the obstacle");
	hit.cdBodyA=self; hit.cdBodyB=root; hit.normal[0]=1;
	params.recoveryEscape=false;
	Check(escape(true).startOverlap, "ordinary strict recovery retains its original overlap contract");
	std::printf("%u failures\n", failures);
	return failures ? 1 : 0;
}
