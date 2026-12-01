#pragma once

class TESObjectREFR;
namespace Drivables
{
	struct Config;
	namespace DrivingHeadingStrip
	{
		//heading is clockwise radians from north, the convention of TESObjectREFR rotation.z
		void Update(TESObjectREFR* vehicle, const Config& config, float heading, bool mountComplete);
		void Hide();
		void Reset();
	}
}
