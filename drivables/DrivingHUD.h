#pragma once

namespace Drivables
{
	struct Config;
	namespace DrivingHUD
	{
		void Hide(const Config& config);
		void Restore();
		//the native compass lives in the HitPoints group, which these rides keep
		bool KeepsNativeCompass(const Config& config);
	}
	namespace DrivingCompass
	{
		void InitHooks();
	}
	namespace BicycleHUD
	{
		void InitHooks();
		void Update();
	}
}
