#pragma once

#include <cstddef>
#include "../dynamics/FlightShellTypes.h"
#include "../dynamics/LandingFootprint.h"

class TESObjectREFR;
struct hkMatrix3x4;

//havok convex cast wrapper for the rigid flight shell. every engine layout this
//package relies on is asserted or byte checked exactly once, here or in Init

namespace FlightQuery
{
	enum Capability : std::uint32_t
	{
		kCapExactCast = 1,
		kCapEnvelopeCast = 2,
		kCapStartOverlapClassify = 4,
		kCapOccupantCast = 8
	};

	struct Params
	{
		float supportMinNormalZ = 0.55f;
		bool strictRecovery = false;
		bool recoveryEscape = false;
		FlightShell::Vec3 recoveryDirection;
		bool allowActorImpact = false;
		bool hoverContact = false;
		//normalised from this Execute's displacement, never retained between queries
		FlightShell::Vec3 hoverDirection;
		bool parkedRighting = false;
		//slow wheel-driven casts allow road contact and separation from an existing touch.
		bool driveSurface = false;
		FlightShell::Vec3 driveDirection;
		FlightShell::Vec3 driveOrigin;
		float driveYaw = 0;
		//optional native columns for an exact non-live cast; borrowed only during Execute
		const hkMatrix3x4* rotation = nullptr;
		//refs treated as self besides the proxy hull, the vehicle creature and the
		//mounted driver ride on the hull and are never traffic. race planning also
		//lists every other racer here, their geometry belongs to the traffic sweep
		static constexpr unsigned kExcludeSlots = 20;
		std::uint32_t excludeRefID[kExcludeSlots] = {};
		//world axis aligned yaw envelope bounds, game units about the shell origin,
		//supplied by the planner from its proven containment analysis. halfXY <= 0
		//means no envelope has been proved and envelope casts fail
		float envelopeHalfXY = 0;
		float envelopeMinZ = 0;
		float envelopeMaxZ = 0;
		FlightShell::Vec3 driveMin, driveMax;
		float driveMargin = 0;
		//a planner pose whose height came from the route rather than from the surface
		//under it. near flat support geometry there is a height guess, never a blocker
		bool predictedPose = false;
		//a hull swept in the attitude the road gives it rather than its own: world geometry it starts inside is that attitude's error
		bool predictedAttitude = false;
		//that hull starts where the ride stands: placed scenery it starts against is a contact, not the attitude's error
		bool liveStart = false;
		//a ride its character controller moves, a living mount: a drive envelope in a given pose is cast in that controller's world with its filter
		bool characterController = false;
		//a ride swept as its pilot rides it: walkable ground is ground only within stepLimit over the swept box's bottom where the box stands, a phantom that is no controller is a sensor
		bool piloted = false;
		float stepLimit = 0;
		//a loose body lighter than looseLimit a piloted ride bats aside as a driven hull does, 0 meets every body as solid. a hull's limit is looseRatio of its own havok mass, a body with no hull keeps the limit it is given
		float looseLimit = 0, looseRatio = 0;
	};

	//pipeline hkpCdPoint exactly as 0xCD3B20/0xCAB970 read it: contact position,
	//world normal with the cast fraction in w, then the two cdBody pointers. points
	//delivered to the start collector carry a signed closest distance in the w slot
	struct HkCdPointView
	{
		float pos[4];
		float normal[3];
		float fraction;		//0x1C
		void* cdBodyA;		//0x20
		void* cdBodyB;		//0x24
	};
	static_assert(offsetof(HkCdPointView, fraction) == 0x1C, "hkpCdPoint fraction slot");
	static_assert(sizeof(HkCdPointView) == 0x28, "pipeline hkpCdPoint size");

	//hkpLinearCastInput as built at 0xE46560 and consumed at 0xCFAED0. to is the
	//world space target position, the caster derives path = to - transform.translation.
	//startPointTolerance expands the start aabb through GetSpaceDiagonal and replaces
	//the collision input tolerance for start point collection, maxExtraPenetration is
	//copied into the agent level cast input. the engine passes FLT_EPSILON for both
	struct alignas(16) HkLinearCastInput
	{
		float to[4];
		float maxExtraPenetration;	//0x10
		float startPointTolerance;	//0x14
		float pad18[2];
	};
	static_assert(offsetof(HkLinearCastInput, maxExtraPenetration) == 0x10, "cast input layout");
	static_assert(offsetof(HkLinearCastInput, startPointTolerance) == 0x14, "cast input layout");

	//fixed scalar collector. the engine contract is the vtable pointer at +0x00 with
	//addCdPoint in slot 1 (thiscall, one stack arg, retn 4, vtable 0x10C476C) and the
	//early out float at +0x04 which 0xCFAE50 returns to the broadphase caster after
	//every handle. everything else is private state, never grows, never allocates,
	//never keeps an engine pointer past the query
	struct FixedCollector
	{
		const void* const* vtbl;
		float earlyOut;
		const void* selfCollidable;
		const Params* params;
		FlightShell::CastKind kind;
		bool startTrack;
		std::uint16_t sourceGroup;
		std::uint32_t sourceRefID;
		bool hasObstruction;
		bool hasSupport;
		bool trafficVeto;
		bool startOverlap;
		float obstructionFrac;
		float obstructionNormal[3];
		FlightShell::Vec3 obstructionPoint, startPoint, supportPoint;
		float supportFrac;
		float supportNormal[3];
		std::uint32_t trafficRefID;
		std::uint32_t obstructionRefID, startRefID, supportRefID;
		float trafficFrac;
		std::uint32_t hitCount;
		std::uint32_t rejectMask;
		std::uint32_t layerMask;
		//controller phantom collidables that are the ride or its rider, never a contact
		const void* own[2];

		void Prepare(FlightShell::CastKind k, bool start, const Params* p,
			const void* self, std::uint16_t group, std::uint32_t selfRefID);
		void Classify(const HkCdPointView& pt);
	};
	static_assert(offsetof(FixedCollector, vtbl) == 0x00, "collector vtable slot");
	static_assert(offsetof(FixedCollector, earlyOut) == 0x04, "collector early out slot");

	//native shape bounds in game units, optionally at the live full body transform.
	bool ReadShapeAabb(TESObjectREFR* proxyRef, FlightShell::Vec3& outMin,
		FlightShell::Vec3& outMax, bool worldSpace = false, int listChild = -1);
	//the corners of the shape's own box where the body stands, tighter than world bounds on a body that stands askew
	bool ReadShapeCorners(TESObjectREFR* ref, FlightShell::Vec3 out[8]);

	//byte probes the verified call targets and sets the capability mask. any probe
	//failure leaves that capability off and logs. occupant casts stay off, the
	//mounted controller ghost filter construction is unproven
	bool Init(std::uint32_t mainThreadId);
	std::uint32_t Capabilities();

	//main thread only. proxyRef is the spawned physics proxy reference whose 3d owns
	//the live hull, not the vehicle creature. resolves the live body fresh, casts a
	//stack collidable that shares the live shape (or the envelope box) with the full
	//live filter copied, classifies every contact synchronously and fills out.
	//false = not proven clear, the caller brakes
	bool Execute(TESObjectREFR* proxyRef, const FlightShell::CastRequest& req,
		FlightShell::CastResult& out, const Params& params = Params());
	//four synchronous wheel patches share the proven convex-cast filter and classifier
	unsigned LandingSurvey(TESObjectREFR* proxyRef, const LandingFootprint::Pose& pose,
		LandingFootprint::Result& out, const Params& params = Params());
}
