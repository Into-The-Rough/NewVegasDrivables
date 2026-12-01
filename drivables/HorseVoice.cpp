#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "audio/SoundPlayback.h"
#include "HorseVoice.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "Log.h"
#include <cmath>

namespace Drivables::HorseVoice
{
	struct Slot { unsigned id = 0; Sound sound; Priority priority = Recovery; float remaining = 0; };
	static Slot s_slots[32];
	static bool s_busy = false, s_reset = false;
	static unsigned s_epoch = 0;
	static Actor* Resolve(unsigned id)
	{
		auto* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		auto* actor = (Actor*)form;
		return actor->IsDeleted() || actor->GetDisabled() || actor->GetDead() ? nullptr : actor;
	}
	static void Clear(Slot& slot)
	{
		Sound sound = slot.sound;
		slot = {};
		SoundPlayback::StopLoopHandle(false, sound);
	}
	struct Operation {
		Operation() { s_busy = true; }
		~Operation() {
			if (s_reset) { for (auto& slot : s_slots) Clear(slot); s_reset = false; }
			s_busy = false;
		}
	};
	static bool Start(unsigned id, const char* path, float gain, Sound& sound)
	{
		auto* actor = Resolve(id);
		auto* root = actor ? actor->GetRefNiNode() : nullptr;
		auto* manager = BSAudioManager::Get();
		if (!root || !manager || !BSWin32Audio::Get()) return false;
		TempNiRefObject lease(root);
		unsigned epoch = s_epoch;
		NiVector3 at = root->WorldTranslate();
		manager->InitSoundPath(sound, path, BSGameSound::kFlag_3D | BSGameSound::kFlag_UnkBit7 | BSGameSound::kFlag_UnkBit8);
		if (sound.soundKey == 0xFFFFFFFF) return false;
		auto* now = Resolve(id);
		if (s_epoch != epoch || !now || now != actor || now->GetRefNiNode() != root) {
			SoundPlayback::StopLoopHandle(false, sound); return false;
		}
		SoundPlayback::PlaceSound(sound, at);
		sound.SetNiNode(root);
		SoundPlayback::SetVolume(sound, gain);
		sound.Play();
		if (s_epoch != epoch) { SoundPlayback::StopLoopHandle(false, sound); return false; }
		return true;
	}
	//cue paths name the living voice folder, a profile's sMountVoice stands in for it
	const char* Path(TESObjectREFR* horse, const char* path, char (&out)[260])
	{
		static constexpr char kLiving[] = "Data\\Sound\\fx\\drivables\\hap_horse\\";
		const Config* profile = ProfileForVehicle(horse);
		if (!profile || !path || _strnicmp(path, kLiving, sizeof(kLiving) - 1) || !_stricmp(profile->mountVoice, kLiving)) return path;
		return _snprintf_s(out, _TRUNCATE, "%s%s", profile->mountVoice, path + sizeof(kLiving) - 1) >= 0 ? out : path;
	}
	bool Play(unsigned id, const char* path, float gain, Priority priority, float seconds)
	{
		if (s_busy || !id || !path || !*path || !std::isfinite(seconds) || seconds <= 0) return false;
		Operation operation;
		Slot* selected = nullptr;
		for (auto& slot : s_slots) {
			if (slot.id == id) { selected = &slot; break; }
			if (!slot.id && !selected) selected = &slot;
		}
		if (!selected || (selected->id && selected->remaining > 0 && selected->priority >= priority)) return false;
		unsigned epoch = s_epoch;
		Clear(*selected);
		if (epoch != s_epoch) return false;
		char voiced[260];
		path = Path(Resolve(id), path, voiced);
		Sound sound;
		if (!Start(id, path, gain, sound) || epoch != s_epoch) return false;
		*selected = { id, sound, priority, seconds };
		Log("horse voice: %08X priority %u %s", id, priority, path);
		return true;
	}
	void Reserve(unsigned id, Priority priority, float seconds)
	{
		if (s_busy || !id) return;
		Operation operation;
		Slot* selected = nullptr;
		for (auto& slot : s_slots) {
			if (slot.id == id) { selected = &slot; break; }
			if (!slot.id && !selected) selected = &slot;
		}
		if (!selected || (selected->id && selected->priority > priority)) return;
		unsigned epoch = s_epoch;
		Clear(*selected);
		if (epoch == s_epoch) { selected->id = id; selected->priority = priority; selected->remaining = seconds; }
	}
	void Foley(unsigned id, const char* path, float gain)
	{
		if (s_busy || !id || !path) return;
		Operation operation;
		Sound sound;
		Start(id, path, gain, sound);
	}
	void Update(float dt)
	{
		if (s_busy || !std::isfinite(dt) || dt <= 0) return;
		Operation operation;
		unsigned epoch = s_epoch;
		for (auto& slot : s_slots) {
			if (!slot.id) continue;
			slot.remaining -= dt;
			if (!Resolve(slot.id)) Clear(slot);
			else if (slot.remaining <= 0) slot = {};
			if (epoch != s_epoch) return;
		}
	}
	void Reset()
	{
		++s_epoch; s_reset = true;
		if (!s_busy) { Operation operation; }
	}
}
