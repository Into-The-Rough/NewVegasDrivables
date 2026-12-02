#pragma once

namespace Drivables::PipBoyPoseTrace {
#if DRIVABLES_BUILD_MODE == 0
	void Frame(unsigned mode, unsigned vehicle);
	bool Camera(unsigned mode, unsigned vehicle);
	void Sample(const char* stage, unsigned vehicle);
#else
	inline void Frame(unsigned, unsigned) {}

	inline bool Camera(unsigned, unsigned) { return false; }

	inline void Sample(const char*, unsigned) {}
#endif
}
