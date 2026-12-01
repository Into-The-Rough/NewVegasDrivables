#pragma once

class TESObjectREFR;
struct NiVector3;
namespace WanderSteer { struct Inputs; }
namespace FormationPeople { struct Clearance; }

namespace Drivables::WanderPeople
{
	//people, creatures and horses on their own legs in a wandering ride's lane, the player among
	//them, fold into its inputs. riders, passengers and vehicles are left to the vehicle feelers
	void Fold(WanderSteer::Inputs& in, TESObjectREFR* ride, float nose, float tail, float halfWidth);
	void Following(FormationPeople::Clearance& out, TESObjectREFR* ride, float heading,
		float nose, float tail, float halfWidth);
	//a body near a ride, someone on foot, a rider or a ridden mount, where it stands and the radius of its bounds
	struct Body {
		unsigned ref = 0;
		float x = 0, y = 0, z = 0, radius = 0;
	};
	//what stands further than this above or below is on another level
	constexpr float kHeightBand = 200.0f;
	//bodies whose bounds come within reach of the ride across the ground, its own rider and anyone the rider may run down left out
	unsigned Bodies(Body* out, unsigned capacity, TESObjectREFR* ride, unsigned rider, float reach);
	//the same of those on their own legs only, riders and ridden mounts left out
	unsigned Afoot(Body* out, unsigned capacity, TESObjectREFR* ride, unsigned rider, float reach);
}
