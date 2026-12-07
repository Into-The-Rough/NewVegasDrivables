#pragma once

namespace Drivables
{
	struct Config;
	namespace DrivingHUD
	{
		void Hide(const Config& config);
		void Restore();
		void Refresh(const Config& config);
		bool HidesHitPoints();
		//the native compass lives in the HitPoints group, which these rides keep
		bool KeepsNativeCompass(const Config& config);
	}
	namespace DrivingCompass
	{
		void InitHooks();
	}
	namespace DrivingJVO {
		void InitHooks();
		void Restore();
	}
	namespace BicycleHUD
	{
		void InitHooks();
		void Update();
	}
}
