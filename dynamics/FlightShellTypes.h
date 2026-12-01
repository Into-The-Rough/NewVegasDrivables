#pragma once

#include <cstdint>
#include "HavokUnits.h"

//frozen plain-data boundary between the engine-free flight planner and the
//havok query wrapper. both packages compile against this file and nothing else
//crosses the boundary. no engine types, no pointers, no allocation

namespace FlightShell
{
	constexpr float kGameUnitsPerMetre = 70.0f;
	constexpr float kGameUnitsPerHavokPos = HavokUnits::kGameUnitsPerPosition;

	struct Vec3
	{
		float x = 0;
		float y = 0;
		float z = 0;
	};

	enum QueryShape : std::uint8_t
	{
		kShapeExactLive,	//the live body shape at a supplied fixed orientation
		kShapeYawEnvelope,	//world axis aligned rotation-invariant box, yaw permitted
		kShapeDriveEnvelope,
		kShapeBoundedEnvelope
	};

	enum CastKind : std::uint8_t
	{
		kCastSupport,		//downward clearance measurement
		kCastSafety,		//one step immediate obstruction
		kCastRouteSegment,	//trajectory candidate segment
		kCastOccupant,		//rider controller shape along the selected route
		kCastOverlapVerify	//start-overlap recovery verification
	};

	//positions are world game units at the canonical shell origin. the wrapper
	//divides by kGameUnitsPerHavokPos exactly once when forming the havok input
	struct CastRequest
	{
		CastKind kind = kCastSafety;
		QueryShape shape = kShapeExactLive;
		//true: the wrapper reads the live body rotation for the start transform,
		//false: yaw below builds it. envelope casts ignore orientation entirely
		bool useLiveOrientation = true;
		float yaw = 0;		//radians, world z, used when !useLiveOrientation
		float sweepSeconds = 0;
		Vec3 envelopeMin, envelopeMax;
		Vec3 pathMargin;
		Vec3 startPos;
		Vec3 endPos;
		std::uint8_t occupantSlot = 0;	//kCastOccupant only, 0 driver 1 passenger
		std::int8_t listChild = -1; //exact live casts only, one child of a list shape body
	};

	//why a raw hit was not accepted, bitmask for diagnostics
	enum RejectClass : std::uint32_t
	{
		kReject_SourceGroup = 1 << 0,	//own hull or grouped occupant
		kReject_ActorRoot = 1 << 1,
		kReject_VehicleRoot = 1 << 2,
		kReject_ClutterRoot = 1 << 3,	//movable clutter, obstruction but never support
		kReject_SteepNormal = 1 << 4,
		kReject_NonFinite = 1 << 5,
		kReject_OutOfRange = 1 << 6,
		kReject_ActorImpact = 1 << 7
	};

	enum QueryStage : std::uint8_t
	{
		kQueryNotIssued,
		kQueryDriveBounds,
		kQueryRotation,
		kQueryCapability,
		kQueryThread,
		kQueryEndpoints,
		kQueryBody,
		kQueryWorld,
		kQueryMotion,
		kQueryLiveTransform,
		kQueryFilter,
		kQueryShape,
		kQueryEnvelopeBounds,
		kQueryComplete
	};

	//classified synchronously inside the collector callback. only stable copies
	//survive the query, never an engine pointer
	struct CastResult
	{
		bool valid = false;			//query executed with a proven filter and shape
		bool startOverlap = false;
		//world normal of the deepest static start contact, pointing at the shell.
		//motion along it separates, motion against it presses in
		Vec3 startNormal;
		Vec3 startPoint;
		bool hasObstruction = false;
		bool hasSupport = false;
		bool trafficVeto = false;	//actor or vehicle in the corridor
		std::uint32_t trafficRefID = 0;
		std::uint32_t obstructionRefID = 0, startRefID = 0, supportRefID = 0;
		float trafficFraction = 0;	//nearest traffic hit along the cast, unset reads touching
		float obstructionFraction = 1.0f;
		Vec3 obstructionNormal;
		Vec3 obstructionPoint;
		float supportFraction = 1.0f;
		Vec3 supportNormal;
		Vec3 supportPoint;
		std::uint32_t hitCount = 0;
		std::uint32_t rejectMask = 0;
		std::uint32_t layerMask = 0; //collision layers of every raw hit, layer 31 and up share the top bit
		float queryMicros = 0;		//diagnostic timing, 0 when not measured
		QueryStage stage = kQueryNotIssued;
	};
}
