#pragma once

#ifndef DRIVABLES_BUILD_MODE
#define DRIVABLES_BUILD_MODE 0
#endif

//values match DrivablesBuild.props
namespace Drivables::BuildMode {
	static_assert(DRIVABLES_BUILD_MODE >= 0 && DRIVABLES_BUILD_MODE <= 2);
	inline constexpr bool Developer = DRIVABLES_BUILD_MODE == 0;
	inline constexpr bool Logging = DRIVABLES_BUILD_MODE != 2;
	inline constexpr bool Testing = DRIVABLES_BUILD_MODE != 2;
	inline constexpr const char* Name = Developer ? "developer" : (Logging ? "tester" : "production");
}
