#pragma once
#include "Config.h"
#include "SceneQueries.h"
#include "../dynamics/HoverGlide.h"
class PlayerCharacter;
namespace Drivables::HoverGlideRuntime
{
	struct Gate
	{
		HoverGlide::Classification sweep;
		bool currentGlide = false;
		bool currentBlock = false;
		int column = 1;
		float distance = 4096.0f;
		float hitX = 0;
		float hitY = 0;
		UInt32 refID = 0;
		UInt8* body = nullptr;
	};
	struct Frame
	{
		float sinHeading, cosHeading, forwardSpeed, leftSpeed, direction, dt;
		const float (&ground)[4];
		float planePitch, planeRoll, height;
		bool supported, enabled;
	};
	Gate Advance(HoverGlide::State& state, TESObjectREFR* veh, PlayerCharacter* pc,
		const Config& c, const SceneQueries::Context& queries, UInt32 filterInfo, Frame frame);
}
