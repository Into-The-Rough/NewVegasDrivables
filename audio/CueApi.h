#pragma once

struct NiVector3;

namespace Drivables
{
	void PlayOneShotVol(const char* file, float volume, const NiVector3* at = nullptr);
	void PlayRandomFromFolder(const char* folder, float volume, const NiVector3* at = nullptr);
	void PlayVehicleSound(const char* path, float volume = 1.0f);
	void PlayAttachedVehicleSound(const char* path, float volume = 1.0f);
	void PlayAttachedVehicleSoundFixedPitch(const char* path, float volume = 1.0f);
}
