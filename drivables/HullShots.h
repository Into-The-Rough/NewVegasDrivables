#pragma once

class TESObjectREFR;

//driven hulls take other shooters' rounds like parked ones, their own occupants' rounds pass
namespace Drivables::HullShots {
	void InitHooks(UInt32 mainThreadId);

	//the sorted ray hits sub_9c0d80 is walking, fractions of length
	struct RayHits {
		const UInt8* data = nullptr;
		SInt32 count = 0;
		float length = 0;
	};

	//the nearest biped bone hit on ref past the fraction, null when the ray misses its body
	const UInt8* BoneHit(const RayHits& hits, UInt32 refID, float afterFraction);
	//distance to the nearest biped bone hit on ref past the fraction, infinity when the ray misses its body
	float BoneHitDistance(const RayHits& hits, UInt32 refID, float afterFraction);
	//distance to ref's own contact past the fraction that lies nearest a distance, a compound hull has one per piece
	float ContactDistance(const RayHits& hits, UInt32 refID, float afterFraction, float nearDistance);
	bool Installed();
}
