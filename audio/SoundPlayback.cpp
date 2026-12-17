#include "internal/prefix.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "audio/SoundPlayback.h"
#include "audio/LoopApi.h"
#include "audio/StartupTrace.h"
#include "drivables/VehicleRefApi.h"
#include "drivables/HorseVoice.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstring>

namespace Drivables::SoundPlayback
{
	//0xad7480 selects the manager internally; its incoming ecx is unused
	constexpr UInt32 kAddr_AudioGetHandle = 0xAD7480;
	constexpr UInt32 kAddr_SoundSetVolume = 0xAD89E0;
	constexpr UInt32 kAddr_SoundPlay = 0xAD8830;				//thiscall(handle, bool)
	constexpr UInt32 kSoundFlagsOneShot = BSGameSound::kFlag_2D | BSGameSound::kFlag_UnkBit8;
	constexpr UInt32 kSoundFlagsLoop = kSoundFlagsOneShot | BSGameSound::kFlag_Loop;
	//0x182, the file sound flags ImpactMixer::PlayWeaponBlock creates before SetPosition
	constexpr UInt32 kSoundFlagsOneShot3D = BSGameSound::kFlag_3D | BSGameSound::kFlag_UnkBit7
		| BSGameSound::kFlag_UnkBit8;
	constexpr UInt32 kAddr_SoundSetMinMaxDistance = 0xAD8BE0;	//thiscall(handle, min, max)
	//a file sound has no SOUN form to copy its attenuation from, GetSoundHandleByFilename
	//leaves both distances unset and the sound carries at full volume anywhere
	constexpr UInt32 kSoundFlagsLoop3D = kSoundFlagsOneShot3D | BSGameSound::kFlag_Loop;
	constexpr float kListenerNearDistance = 300.0f;
	constexpr float kListenerFarDistance = 4000.0f;

	//one fade law for every file sound the plugin places in the world, quadratic
	//from the near distance to silence at the far one
	float ListenerGain(float dist)
	{
		float t = (dist - kListenerNearDistance) / (kListenerFarDistance - kListenerNearDistance);
		if (t < 0) t = 0; else if (t > 1.0f) t = 1.0f;
		return (1.0f - t) * (1.0f - t);
	}
	float ListenerGainTo(const NiVector3& at)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return 1.0f;
		float dx = at.x - pc->position.x, dy = at.y - pc->position.y, dz = at.z - pc->position.z;
		return ListenerGain(sqrtf(dx * dx + dy * dy + dz * dz));
	}

	void PlaceSound(SoundHandle& h, const NiVector3& at)
	{
		h.SetPos(at);
		((void(__thiscall*)(SoundHandle*, float, float))kAddr_SoundSetMinMaxDistance)(
			&h, kListenerNearDistance, kListenerFarDistance);
	}

	void SetPosition(SoundHandle& h, const NiVector3& at)
	{
		h.SetPos(at);
	}

	void SetVolume(SoundHandle& h, float volume)
	{
		((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(&h, volume);
	}

	static void PlayOneShotVolMode(const Source& source, const char* file, float vol, const NiVector3* at,
		NiNode* follow, bool useBankGain)
	{
		if (!file || !*file) return;
		const char* horseCue = strstr(file, "hap_horse\\");
		bool backfireCue = !source.ai && strstr(file, "motorcycle\\drama\\");
		BSWin32Audio* audio = BSWin32Audio::Get();
		if (!audio) {
			if (horseCue) Log("horse sound: %s unavailable, audio manager missing", horseCue + 10);
			if (backfireCue) Log("backfire audio: manager unavailable");
			return;
		}
		SoundHandle h;
		BSAudioManager::Get()->InitSoundPath(h, file, at ? kSoundFlagsOneShot3D : kSoundFlagsOneShot);
		if (useBankGain) vol *= source.bankGain;
		if (!source.ai) StartupTrace::Track(h.soundKey, file, "one-shot", vol);
		if (h.soundKey == 0xFFFFFFFF) {
			if (horseCue) Log("horse sound: %s could not resolve", horseCue + 10);
			if (backfireCue) Log("backfire audio: could not resolve %s", file);
			return;
		}
		if (at) PlaceSound(h, *at);
		if (follow) h.SetNiNode(follow);
		if (vol < 1.0f) ((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(&h, vol);
		bool played = ((bool(__thiscall*)(SoundHandle*, bool))kAddr_SoundPlay)(&h, false);
		if (backfireCue) StartupTrace::Backfire(h.soundKey, source.vehicleID,
			strstr(file, "bang.wav") != nullptr, played, vol, at != nullptr);
		if (!source.ai) StartupTrace::Event(h.soundKey, played ? "play queued" : "play rejected");
		if (horseCue) Log("horse sound: %s key %08X played %u vol %.2f placed %u",
			horseCue + 10, h.soundKey, played ? 1u : 0u, vol, at ? 1u : 0u);
	}

	void PlayOneShotVol(const Source& source, const char* file, float vol, const NiVector3* at)
	{
		PlayOneShotVolMode(source, file, vol, at, nullptr, true);
	}

	//a folder's files are learned from the native picker, which takes the archive lock on every call. once its picks
	//stop turning up new files the learned list answers, and the native picker is asked again now and then
	constexpr UInt32 kSoundFolderFiles = 24;
	constexpr UInt32 kSoundFolderSettle = 8; //native picks in a row that found nothing new
	constexpr UInt32 kSoundFolderRecheck = 16; //learned picks between native ones
	struct SoundFolderHistory
	{
		char folder[260];
		char last[260];
		char files[kSoundFolderFiles][260];
		UInt32 count, quiet, since;
	};
	constexpr UInt32 kSoundFolderHistoryCapacity = 32;
	static SoundFolderHistory s_soundFolderHistory[kSoundFolderHistoryCapacity];
	static UInt32 s_soundFolderHistoryReplace = 0;

	static SoundFolderHistory* SoundHistoryFor(const char* folder)
	{
		for (UInt32 i = 0; i < kSoundFolderHistoryCapacity; i++)
			if (s_soundFolderHistory[i].folder[0]
				&& !_stricmp(s_soundFolderHistory[i].folder, folder))
				return &s_soundFolderHistory[i];
		for (UInt32 i = 0; i < kSoundFolderHistoryCapacity; i++) {
			if (s_soundFolderHistory[i].folder[0]) continue;
			strcpy_s(s_soundFolderHistory[i].folder, folder);
			return &s_soundFolderHistory[i];
		}
		SoundFolderHistory* history = &s_soundFolderHistory[s_soundFolderHistoryReplace];
		s_soundFolderHistoryReplace = (s_soundFolderHistoryReplace + 1)
			% kSoundFolderHistoryCapacity;
		memset(history, 0, sizeof(*history));
		strcpy_s(history->folder, folder);
		return history;
	}

	static void LearnSoundFile(SoundFolderHistory* history, const char* path)
	{
		for (UInt32 i = 0; i < history->count; i++)
			if (!_stricmp(history->files[i], path)) {
				if (history->quiet < kSoundFolderSettle) history->quiet++;
				return;
			}
		if (history->count < kSoundFolderFiles) {
			strcpy_s(history->files[history->count++], path);
			history->quiet = 0;
		} else if (history->quiet < kSoundFolderSettle) history->quiet++;
	}

	static bool PickSoundFile(BSWin32Audio* audio, const char* folder, char (&path)[260])
	{
		if (!audio || !audio->PickSoundFileFromFolder) return false;
		SoundFolderHistory* history = SoundHistoryFor(folder);
		if (history->count && history->quiet >= kSoundFolderSettle && history->since < kSoundFolderRecheck) {
			UInt32 pick = rand() % history->count;
			if (history->count > 1 && !_stricmp(history->files[pick], history->last))
				pick = (pick + 1 + rand() % (history->count - 1)) % history->count;
			strcpy_s(path, history->files[pick]);
			strcpy_s(history->last, path);
			history->since++;
			return true;
		}
		history->since = 0;
		strcpy_s(path, folder);
		if (!audio->PickSoundFileFromFolder(path)) return false;
		LearnSoundFile(history, path);
		//vanilla's ten-slot cursor at 0x5e3861 never advances, so interleaved
		//folders overwrite slot zero; a repeat gets one more native pick
		if (history->last[0] && !_stricmp(path, history->last)) {
			char retry[260];
			strcpy_s(retry, folder);
			if (audio->PickSoundFileFromFolder(retry)) {
				strcpy_s(path, retry);
				LearnSoundFile(history, path);
			}
		}
		strcpy_s(history->last, path);
		return true;
	}

	bool PickFromFolder(const char* folder, char (&path)[260])
	{
		return folder && PickSoundFile(BSWin32Audio::Get(), folder, path);
	}

	static void PlayRandomFromFolderMode(const Source& source, const char* folder, float vol,
		const NiVector3* at, bool varyPitch, NiNode* follow = nullptr,
		bool useBankGain = true)
	{
		char path[260];
		BSWin32Audio* audio = BSWin32Audio::Get();
		if (!PickSoundFile(audio, folder, path)) return;
		SoundHandle h;
		BSAudioManager::Get()->InitSoundPath(h, path, at ? kSoundFlagsOneShot3D : kSoundFlagsOneShot);
		if (useBankGain) vol *= source.bankGain;
		if (!source.ai) StartupTrace::Track(h.soundKey, path, "folder one-shot", vol);
		if (h.soundKey == 0xFFFFFFFF) return;
		if (at) PlaceSound(h, *at);
		if (follow) h.SetNiNode(follow);
		if (vol < 1.0f) ((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(&h, vol);
		if (varyPitch) h.SetSpeed(0.92f + (rand() % 100) * 0.0016f);
		((bool(__thiscall*)(SoundHandle*, bool))kAddr_SoundPlay)(&h, false);
		if (!source.ai) StartupTrace::Event(h.soundKey, "play queued");
		Log("sim: oneshot %s vol %.2f", path + 24, vol);
	}

	void PlayRandomFromFolder(const Source& source, const char* folder, float vol,
		const NiVector3* at, bool varyPitch)
	{
		PlayRandomFromFolderMode(source, folder, vol, at, varyPitch);
	}

	//a horse recording on a living mount's own bank is what that mount sounds like
	static const char* MountCue(const Source& source, const char* path, char (&out)[260])
	{
		return path && strstr(path, "hap_horse\\") ? HorseVoice::Route(ResolveVehicleRef(source.vehicleID), path, out) : path;
	}

	void PlayVehicleSound(const Source& source, const char* path, float vol, bool varyPitch)
	{
		char routed[260];
		path = MountCue(source, path, routed);
		if (!path || SoundDisabled(path)) return;
		TESObjectREFR* veh = ResolveVehicleRef(source.vehicleID);
		const NiVector3* at = veh ? &veh->position : nullptr;
		//a file sound carries no attenuation data (the form callback the audio manager
		//would read it through is a null stub), so the falloff is applied here on the
		//volume, the 3d flags still give the pan
		float gain = 1.0f;
		float dist = -1.0f;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (at && pc) {
			float dx = at->x - pc->position.x, dy = at->y - pc->position.y, dz = at->z - pc->position.z;
			dist = sqrtf(dx * dx + dy * dy + dz * dz);
			gain = ListenerGain(dist);
		}
		//the handle path applies the bank gain, refreshed here so a sound at ride
		//start does not play on the stale value
		if (source.ai) source.bankGain = gain;
		const char* tail = strrchr(path, '\\');
		Log("sim: vehicle sound %s placed %d dist %.0f gain %.2f ai %d", tail ? tail + 1 : path,
			at ? 1 : 0, dist, gain, source.ai ? 1 : 0);
		if (gain < 0.02f) return;
		size_t length = strlen(path);
		if (path[length - 1] == '\\') PlayRandomFromFolderMode(source, path, vol, at, varyPitch);
		else PlayOneShotVol(source, path, vol, at);
	}

	void PlayAttachedVehicleSound(const Source& source, const char* path, float vol, bool varyPitch)
	{
		char routed[260];
		path = MountCue(source, path, routed);
		if (!path || SoundDisabled(path)) return;
		bool listener = source.playerBank && !source.ai && !source.passive;
		NiNode* follow = nullptr;
		if (!listener) {
			TESObjectREFR* veh = ResolveVehicleRef(source.vehicleID);
			follow = veh ? veh->GetRefNiNode() : nullptr;
			if (!follow) {
				Log("vehicle audio: attached cue skipped, no 3d vehicle %08X path %s", source.vehicleID, path);
				return;
			}
		}
		const NiVector3* at = follow ? &follow->WorldTranslate() : nullptr;
		Log("vehicle audio: attached %s vehicle %08X gain %.2f path %s",
			listener ? "2d" : "follow-3d", source.vehicleID, vol, path);
		//native distance attenuation follows the node; don't bake the bank's current distance into the cue
		if (path[strlen(path) - 1] == '\\')
			PlayRandomFromFolderMode(source, path, vol, at, varyPitch, follow, false);
		else PlayOneShotVolMode(source, path, vol, at, follow, false);
	}

	void StartLoopFile(const Source& source, SoundHandle* h, const char* file, float vol)
	{
		if (!file || !*file) return;
		BSWin32Audio* audio = BSWin32Audio::Get();
		if (!audio) return;
		char picked[260];
		const char* selected = file;
		size_t length = strlen(file);
		if (file[length - 1] == '\\') {
			if (!PickSoundFile(audio, file, picked)) return;
			selected = picked;
		}
		//the player's loops sit at the camera, an ai bank's are placed on its vehicle
		TESObjectREFR* veh = source.ai ? ResolveVehicleRef(source.vehicleID) : nullptr;
		((void(__thiscall*)(void*, SoundHandle*, const char*, UInt32, void*))kAddr_AudioGetHandle)(
			audio, h, selected, veh ? kSoundFlagsLoop3D : kSoundFlagsLoop, nullptr);
		float gain = vol * source.bankGain;
		if (!source.ai && source.driving) gain *= source.loadGain;
		if (!source.ai) StartupTrace::Track(h->soundKey, selected, "bank loop", gain);
		if (h->soundKey == 0xFFFFFFFF) return;
		if (veh) PlaceSound(*h, veh->position);
		((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(h, gain);
		((bool(__thiscall*)(SoundHandle*, bool))kAddr_SoundPlay)(h, false);
		if (!source.ai) StartupTrace::Event(h->soundKey, "play queued");
		const char* tail = strrchr(selected, '\\');
		Log("sim: loop %s ai %u", tail ? tail + 1 : selected, source.ai ? 1u : 0u);
	}

	void StopLoopHandle(bool tracePlayer, SoundHandle& handle)
	{
		if (handle.soundKey == 0xFFFFFFFF) return;
		if (tracePlayer) StartupTrace::Event(handle.soundKey, "stop loop", true);
		((bool(__thiscall*)(SoundHandle*))0xAD88F0)(&handle);
		handle = SoundHandle();
	}

	void StartLoop3DAt(SoundHandle* h, const char* file, float vol, const NiVector3& at)
	{
		BSWin32Audio* audio = BSWin32Audio::Get();
		if (!audio) return;
		((void(__thiscall*)(void*, SoundHandle*, const char*, UInt32, void*))kAddr_AudioGetHandle)(
			audio, h, file, kSoundFlagsLoop3D, nullptr);
		if (h->soundKey == 0xFFFFFFFF) return;
		PlaceSound(*h, at);
		((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(h, vol);
		((bool(__thiscall*)(SoundHandle*, bool))kAddr_SoundPlay)(h, false);
	}

	static float DbToLin(float db)
	{
		if (db <= -60.0f) return 0;
		float lin = powf(10.0f, db / 20.0f);
		return lin > 1.0f ? 1.0f : lin;
	}

	void SetLoopVolDb(const Source& source, SoundHandle& h, float db)
	{
		if (h.soundKey != 0xFFFFFFFF) {
			float gain = DbToLin(db) * source.bankGain;
			if (!source.ai && source.driving) gain *= source.loadGain;
			if (!source.ai) StartupTrace::Gain(h.soundKey, gain);
			((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(&h, gain);
		}
	}

	bool StartCue(SoundHandle& h, const char* file, float db, bool loop)
	{
		if (!file || !*file || !BSWin32Audio::Get()) return false;
		BSAudioManager::Get()->InitSoundPath(h, file, loop ? kSoundFlagsLoop : kSoundFlagsOneShot);
		if (h.soundKey == 0xFFFFFFFF) return false;
		((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(&h, DbToLin(db));
		((bool(__thiscall*)(SoundHandle*, bool))kAddr_SoundPlay)(&h, false);
		return true;
	}

	bool StartCueLoop(SoundHandle& h, const char* file, float db) { return StartCue(h, file, db, true); }

	bool StartCueAt(SoundHandle& h, const char* file, float volume, const NiVector3& at)
	{
		if (!file || !*file || !BSWin32Audio::Get()) return false;
		BSAudioManager::Get()->InitSoundPath(h, file, kSoundFlagsOneShot3D);
		if (h.soundKey == 0xFFFFFFFF) return false;
		PlaceSound(h, at);
		((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(&h, volume);
		((bool(__thiscall*)(SoundHandle*, bool))kAddr_SoundPlay)(&h, false);
		return true;
	}

	void SetLoopPitchPct(SoundHandle& h, float pct)
	{
		if (h.soundKey != 0xFFFFFFFF) h.SetSpeed(1.0f + pct * 0.01f);
	}
}
