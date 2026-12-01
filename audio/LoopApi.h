#pragma once

struct Sound;
namespace Drivables
{
	using SoundHandle = Sound;
	inline bool SoundDisabled(const char* path) { return !path[0] || !_stricmp(path, "none"); }
	float Approach(float current, float target, float rate, float dt);
	float Remap(float value, float inA, float inB, float outA, float outB);
	void StartLoopFile(SoundHandle* handle, const char* file, float volume);
	void StopLoopHandle(SoundHandle& handle);
	void SetLoopVolDb(SoundHandle& handle, float db);
	void SetLoopPitchPct(SoundHandle& handle, float pct);
}
