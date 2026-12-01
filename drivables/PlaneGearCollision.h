#pragma once
#include "nvse/GameTypes.h"
class TESObjectREFR;
namespace Drivables {
	struct Config;
	namespace PlaneGearCollision {
		void Want(UInt32 hullID, TESObjectREFR* hull, const Config& profile, bool wanted);
		void Service();
		void Drop(UInt32 hullID);
		UInt32 ProxyID(UInt32 hullID);
		//a gear block a live slot placed, any other ref of a gear base came back from a save and belongs to nothing
		bool Owns(UInt32 refID);
		void Reset();
	}
}
