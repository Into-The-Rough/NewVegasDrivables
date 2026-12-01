#pragma once
#include "TrackBelt.h"
#include "TravelStopCore.h"
#include <cmath>

namespace TrackBeltStops {
	//the two support stations of a side are its corner springs and their stops
	constexpr unsigned kPerSide = TrackBelt::kStations - 2;
	constexpr unsigned kMax = 2 * kPerSide;
	//game units a second a stop pressed past its limit is eased back out at, the road car stops' metre a second
	constexpr float kRecovery = 70.0f;
	//hull-frame height of a support's running face, the plane its spring rests on and a stop's z counts from
	constexpr float kSupportFaceZ = 0;
	//stop solve passes once a held station carries, gripping stations on two faces settle slower than frictionless ones
	constexpr int kHeldPasses = 32;

	struct Stop {
		float x = 0, y = 0, z = 0; //running face in the hull frame, z above the plane the springs rest on
		float travel = 0; //rise a sprung road wheel allows before it stops, 0 under the sprocket and idler
		float reach = 0; //wheel radius, a step this far past the stop is left to the hull
		bool sprung = false;
	};

	enum Fit {
		kFits,
		kBuried,
		kGroundRun
	};

	inline bool Support(unsigned index)
	{
		return index == TrackBelt::kEndStations || index == TrackBelt::kEndStations + TrackBelt::kSpanStations - 1;
	}

	//stations are relative to the supports' rest plane, ground is that plane in the hull frame
	inline unsigned Build(const TrackBelt::Station* stations, unsigned count, float ground, float frontTravel,
		float rearTravel, float frontRadius, float rearRadius, Stop* out)
	{
		if (!stations || count != TrackBelt::kStations || !out || !std::isfinite(ground)) return 0;
		unsigned used = 0;
		for (unsigned i = 0; i < count; i++) {
			if (Support(i)) continue;
			const TrackBelt::Station& station = stations[i];
			bool front = station.point.x >= 0;
			Stop& stop = out[used++];
			stop.x = station.point.x;
			stop.y = station.point.y;
			stop.z = station.point.z + ground;
			stop.sprung = station.sprung;
			stop.travel = station.sprung ? TravelStopCore::StopTravel(front ? frontTravel : rearTravel) : 0;
			stop.reach = front ? frontRadius : rearRadius;
			if (!std::isfinite(stop.z) || !std::isfinite(stop.travel) || !(stop.reach > 0)) return 0;
		}
		return used;
	}

	//the hull resting on its springs on level ground stands clear of every stop, and each end run climbs
	//off the ground run, or the supports do not bound what the belt stands on
	inline Fit Check(const Stop* stops, unsigned count)
	{
		if (!stops || !count) return kBuried;
		float span = -INFINITY;
		for (unsigned i = 0; i < count; i++) {
			if (!stops[i].sprung) continue;
			if (!(stops[i].z + stops[i].travel > 0)) return kBuried;
			if (stops[i].z > span) span = stops[i].z;
		}
		for (unsigned i = 0; i < count; i++) {
			if (stops[i].sprung) continue;
			if (!(stops[i].z > span + TrackBelt::kSameLink)) return kGroundRun;
			if (!(stops[i].z > 0)) return kBuried;
		}
		return kFits;
	}

	//highest ground the station's ray takes, a taller face is the hull's
	inline float Ceiling(const Stop& stop, float faceZ)
	{
		return faceZ + stop.travel + stop.reach;
	}

	//height the ground may still rise under the station before it stops
	inline float Gap(const Stop& stop, float faceZ, float ground)
	{
		return faceZ + stop.travel - ground;
	}

	inline bool Engages(const Stop& stop, float gap)
	{
		return TravelStopCore::Climbable(gap, stop.reach);
	}

	//the struck face's unit normal turned up, false for a face steeper than a wheel stands on
	inline bool FaceNormal(float x, float y, float z, float out[3])
	{
		float length = std::sqrt(x * x + y * y + z * z);
		if (!std::isfinite(length) || length < 1.0e-4f) return false;
		if (z < 0) length = -length;
		out[0] = x / length;
		out[1] = y / length;
		out[2] = z / length;
		return out[2] >= TravelStopCore::kMinNormalZ;
	}

	//closing speed the station may keep along the face normal this step, all in one length unit
	inline float Allowed(float gap, const float normal[3], float dt, float recovery)
	{
		return TravelStopCore::RecoveringApproach(gap * normal[2], dt, recovery);
	}

	//coulomb pass of a held station along two face tangents, accumulated stays within limit
	inline void Grip(const float slip[2], const float inverseMass[2], float limit, float accumulated[2], float delta[2])
	{
		float next[2];
		for (int k = 0; k < 2; k++) {
			bool valid = std::isfinite(slip[k]) && std::isfinite(inverseMass[k]) && inverseMass[k] > 0;
			next[k] = accumulated[k] - (valid ? slip[k] / inverseMass[k] : 0);
		}
		float length = std::sqrt(next[0] * next[0] + next[1] * next[1]);
		float bound = std::isfinite(limit) && limit > 0 ? limit : 0;
		if (!(length <= bound)) {
			float scale = length > 0 && std::isfinite(length) ? bound / length : 0;
			next[0] *= scale;
			next[1] *= scale;
		}
		for (int k = 0; k < 2; k++) {
			delta[k] = next[k] - accumulated[k];
			accumulated[k] = next[k];
		}
	}
}
