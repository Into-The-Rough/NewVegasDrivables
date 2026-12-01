#pragma once
#include <cmath>
#include <cstdint>
#include "drivables/RideDestinations.h"

namespace Drivables {
	namespace UnderFire {
		enum Response : uint8_t {
			kUnrolled,
			kFlee, //keeps the wheel and drives on for its destination at a raised pace
			kHunt, //keeps the wheel and turns its fight into a hunt
			kStepOut //leaves the seat and fights on foot
		};

		//a fleeing ride drives at this multiple of its cruise
		constexpr float kFleeAggression = 2.0f;
		//a fleeing ride with no destination of its own runs this far along its heading, away from its attacker
		constexpr float kFleeDistance = 12000.0f;
		constexpr float kFleeArrival = 1500.0f;

		//equal thirds of a roll in [0, 1], out of range rolls fall in the nearest third. a ride that tows cannot hunt with its
		//trailer behind it, it halves its roll between fleeing and stepping out
		inline Response Roll(double roll, bool tows = false)
		{
			if (tows) return roll < 0.5 ? kFlee : kStepOut;
			if (roll < 1.0 / 3) return kFlee;
			return roll < 2.0 / 3 ? kHunt : kStepOut;
		}

		//only a passive ride that is not exposed answers fire with a roll, once
		inline bool Rolls(Response current, bool attacked, bool hostile, bool exposed)
		{
			return current == kUnrolled && attacked && !hostile && !exposed;
		}

		inline bool Timid(float confidence)
		{
			return std::isfinite(confidence) && confidence >= 0 && confidence < 1.5f;
		}

		inline bool Answers(Response current, bool attacked, bool hostile, bool exposed, float confidence)
		{
			return Rolls(current, attacked, hostile, exposed)
				|| (current == kUnrolled && attacked && Timid(confidence));
		}

		inline Response Answer(float confidence, double roll, bool tows = false)
		{
			return Timid(confidence) ? kFlee : Roll(roll, tows);
		}

		inline float Pace(float cruise, float top, float gallop, bool mount)
		{
			if (!std::isfinite(cruise) || cruise <= 0 || !std::isfinite(top) || top <= 0) return cruise;
			float wanted = mount && std::isfinite(gallop) && gallop > 0 ? gallop : cruise * kFleeAggression;
			return std::fmin(50.0f, std::fmin(top, std::fmax(cruise, wanted)));
		}

		inline bool LeavesSeat(Response response, bool attacked, bool hostile, bool exposed)
		{
			return attacked && !hostile && response != kFlee && (exposed || response == kStepOut);
		}

		//a hostile ride hunts every fight it is in unless it flees, a passive one only once it rolled the hunt
		inline bool HuntsFight(Response response, bool hostile) { return hostile ? response != kFlee : response == kHunt; }

		inline float Aggression(Response response) { return response == kFlee ? kFleeAggression : 1.0f; }

		inline const char* Name(Response response)
		{
			switch (response) {
				case kFlee: return "flees";
				case kHunt: return "hunts";
				case kStepOut: return "steps out";
				default: return "has not answered";
			}
		}

		//the way along the heading that leads away from the attacker, heading grows clockwise from +y
		inline float FleeBearing(float heading, float x, float y, float fromX, float fromY)
		{
			return sinf(heading) * (x - fromX) + cosf(heading) * (y - fromY) >= 0 ? heading : heading + 3.14159265f;
		}

		//a destination the flee distance out on the bearing, bound to the ref the ride runs from
		inline RideDestinations::Destination FleePoint(uint32_t fromRefID, float x, float y, float z, float bearing)
		{
			return {fromRefID, x + sinf(bearing) * kFleeDistance, y + cosf(bearing) * kFleeDistance, z, kFleeArrival};
		}
	}
}
