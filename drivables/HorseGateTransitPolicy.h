#pragma once

namespace Drivables::HorseGateTransitPolicy
{
	//horse centre to door origin, the gate meshes are wide and their origin sits mid-gate
	constexpr float kGateReach = 450.0f;
	constexpr float kGateFacingCos = 0.35f;
	constexpr float kArmSeconds = 2.0f;
	constexpr float kTravelTimeout = 60.0f;
	constexpr float kSettleSeconds = 0.2f;
	constexpr float kMountReadySeconds = 3.0f;
	constexpr float kMoveRetrySeconds = 1.5f;
	//sent ahead of the rider's landing so the two capsules never load inside each other
	constexpr float kLandingAhead = 160.0f;
	constexpr float kLandingRise = 30.0f;
	constexpr float kStandTolerance = 40.0f;
	constexpr float kWaitLogSeconds = 0.5f;
	constexpr float kStandForward[] = { 0.0f, 80.0f, 160.0f, 240.0f, 320.0f, 420.0f };
	constexpr float kStandSide[] = { 0.0f, 90.0f, -90.0f, 180.0f, -180.0f };
	constexpr float kStandMaxRise = 100.0f;
	constexpr float kBodyHalfLength = 100.0f;
	constexpr float kBodyHalfWidth = 30.0f;
	constexpr float kShoulderHeight = 100.0f;
	constexpr float kHeadroom = 220.0f;
	constexpr float kMinGroundNormalZ = 0.7f;
	//rider to the spot he pressed at, and to the far side's xtel landing
	constexpr float kSourceRange = 650.0f;
	constexpr float kArrivalRange = 1024.0f;

	enum class Side { Elsewhere, Source, Destination };

	template<class Point>
	float DistanceSquared(const Point& a, const Point& b)
	{
		float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
		return x * x + y * y + z * z;
	}

	//strip gates share one worldspace and their two ranges can overlap, the nearer end wins
	template<class Point>
	Side Locate(const Point& rider, unsigned worldID, const Point& origin, unsigned sourceWorldID,
		const Point& landing, unsigned destinationWorldID)
	{
		float toOrigin = DistanceSquared(rider, origin);
		float toLanding = DistanceSquared(rider, landing);
		bool source = worldID && worldID == sourceWorldID && toOrigin <= kSourceRange * kSourceRange;
		bool destination = worldID && worldID == destinationWorldID
			&& toLanding <= kArrivalRange * kArrivalRange;
		if (source && destination) return toOrigin <= toLanding ? Side::Source : Side::Destination;
		if (destination) return Side::Destination;
		if (source) return Side::Source;
		return Side::Elsewhere;
	}
}
