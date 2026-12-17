#pragma once

struct Sound;
struct NiVector3;

namespace Drivables::SoundPlayback
{
	struct Source
	{
		//native calls consume these values at different points in each cue
		const UInt32& vehicleID;
		const bool& ai;
		const bool& driving;
		const bool& passive;
		float& bankGain;
		const float& loadGain;
		bool playerBank;
	};

	float ListenerGain(float distance);
	float ListenerGainTo(const NiVector3& at);
	void PlaceSound(Sound& handle, const NiVector3& at);
	void SetPosition(Sound& handle, const NiVector3& at);
	void SetVolume(Sound& handle, float volume);
	void PlayOneShotVol(const Source& source, const char* file, float volume, const NiVector3* at);
	//a random file of a sound folder, learned from the native picker so the archive lock is not taken on every play
	bool PickFromFolder(const char* folder, char (&path)[260]);
	void PlayRandomFromFolder(const Source& source, const char* folder, float volume,
		const NiVector3* at, bool varyPitch = true);
	void PlayVehicleSound(const Source& source, const char* path, float volume, bool varyPitch = true);
	void PlayAttachedVehicleSound(const Source& source, const char* path, float volume, bool varyPitch = true);
	void StartLoopFile(const Source& source, Sound* handle, const char* file, float volume);
	void StartLoop3DAt(Sound* handle, const char* file, float volume, const NiVector3& at);
	void StopLoopHandle(bool tracePlayer, Sound& handle);
	void SetLoopVolDb(const Source& source, Sound& handle, float db);
	//a 2d loop the player hears at a set level, outside every vehicle bank: horn, siren, missile warning
	bool StartCueLoop(Sound& handle, const char* file, float db);
	bool StartCue(Sound& handle, const char* file, float db, bool loop);
	//a one-shot heard from a point in the world, kept in a handle so it can be cut short
	bool StartCueAt(Sound& handle, const char* file, float volume, const NiVector3& at);
	void SetLoopPitchPct(Sound& handle, float percent);
}
