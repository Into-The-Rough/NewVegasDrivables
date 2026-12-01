#pragma once

namespace Drivables
{
	enum SuspensionSoundKind : UInt8 {
		kSuspension_Bump,
		kSuspension_HardBump,
		kSuspension_Landing
	};

	void PlaySuspensionThud(float vol, SuspensionSoundKind kind = kSuspension_Bump);
}
