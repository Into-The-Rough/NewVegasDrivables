#pragma once

class TESObjectREFR;
class NiAVObject;

//mist off an air-cushion skirt running over water, and the fan's blast flattening the water behind it
namespace Drivables::BoatSpray {
	struct Hull {
		float x, y; //world position
		float forwardX, forwardY, leftX, leftY;
		float velocityX, velocityY; //metres per second
		float throttle, scale;
	};

	using WaterAt = bool (*)(TESObjectREFR* vehicle, float x, float y, float& height);

	void Emit(TESObjectREFR* vehicle, NiAVObject* follow, const Hull& hull, WaterAt water, float dt);
}
