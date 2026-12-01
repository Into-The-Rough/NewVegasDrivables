#pragma once

namespace Drivables
{
	namespace CamTrim
	{
		void InstallHook();
		bool InputHookLive();
		void BeginDrive(const char* section);
		void EndDrive();
		void Reload();
		const char* UpdateInput(float dt, bool allowInput);
		float Height();
		float Dist();
	}
}
