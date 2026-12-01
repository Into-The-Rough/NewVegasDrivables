#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "HorseHoofAudio.h"
#include "HorseHoofAudioPolicy.h"
#include "HorseHoofAudioPaths.h"
#include "drivables/SessionLimits.h"
#include "drivables/Log.h"
#include <atomic>

namespace Drivables::HorseHoofAudio {
	constexpr unsigned kSlots = kMaxAiSessions + 1;
	constexpr unsigned kBanks = static_cast<unsigned>(Bank::Count);
	constexpr uint32_t kSoundByFilename = 0xAD7480;
	constexpr uint32_t kDispatchCall = 0x493681, kFilenameCall = 0x5F2DD6;
	constexpr const char* kNames[kBanks] = {"generic", "stone", "broken", "dirt", "grass", "sand", "wood", "metal", "hollow", "sheet"};
	static_assert(std::atomic<uint64_t>::is_always_lock_free);
	static_assert(sizeof(kPaths) / sizeof(kPaths[0]) == kBanks - 1);
	static std::atomic<uint64_t> s_slots[kSlots];
	static std::atomic<uint32_t> s_form{0}, s_available{0};
	static std::atomic<unsigned> s_variants[kBanks], s_native[kBanks], s_direct[kBanks];
	static float s_remaining[kSlots]{}, s_elapsed = 0;
	static CallDetour s_dispatch, s_filename;
	static thread_local uint32_t s_actor = 0;
	static bool s_installed = false;

	void Clear(unsigned slot)
	{
		if (slot >= kSlots) return;
		s_slots[slot].store(0, std::memory_order_relaxed);
		s_remaining[slot] = 0;
	}

	void Tick(float dt)
	{
		for (unsigned slot = 0; slot < kSlots; ++slot) {
			if (!std::isfinite(dt) || dt <= 0 || dt > .1f || (s_remaining[slot] -= dt) <= 0) Clear(slot);
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		s_elapsed += dt;
		if (s_elapsed < 2) return;
		s_elapsed = 0;
		for (unsigned bank = 0; bank < kBanks; ++bank) {
			unsigned native = s_native[bank].exchange(0, std::memory_order_relaxed);
			unsigned direct = s_direct[bank].exchange(0, std::memory_order_relaxed);
			if (native || direct) Log("hoof material: %s native %u direct %u", kNames[bank], native, direct);
		}
	}

	void Publish(unsigned slot, uint32_t actor, uint32_t generation, uintptr_t cell,
		const NiVector3& position, const HorseHoofContact::Surface& surface)
	{
		if (slot >= kSlots) return;
		unsigned bank = static_cast<unsigned>(Select(surface, actor, generation, cell,
			position.x, position.y, position.z));
		s_remaining[slot] = bank ? kMaximumAge - surface.age : 0;
		//one atomic value keeps the actor and bank together across native animation workers
		s_slots[slot].store(bank ? (uint64_t{bank} << 32) | actor : 0, std::memory_order_relaxed);
	}

	static const char* Path(uint32_t actor, bool native)
	{
		unsigned bank = 0;
		if (actor) {
			for (auto& slot : s_slots) {
				uint64_t value = slot.load(std::memory_order_relaxed);
				if (static_cast<uint32_t>(value) != actor) continue;
				bank = static_cast<unsigned>(value >> 32);
				break;
			}
		}
		if (!(s_available.load(std::memory_order_relaxed) & (1u << bank))) bank = 0;
		(native ? s_native[bank] : s_direct[bank]).fetch_add(1, std::memory_order_relaxed);
		if (!bank) return nullptr;
		constexpr unsigned order[5] = {0, 3, 1, 4, 2};
		unsigned variant = s_variants[bank].fetch_add(1, std::memory_order_relaxed) % 5;
		return kPaths[bank - 1][order[variant]];
	}

	static Sound* __fastcall Filename(void* audio, void*, Sound* handle, const char* path,
		uint32_t flags, TESSound* sound)
	{
		if (sound && sound->refID == s_form.load(std::memory_order_relaxed)) {
			if (const char* selected = Path(s_actor, true)) path = selected;
		}
		return ((Sound * (__thiscall*)(void*, Sound*, const char*, uint32_t, TESSound*))
				s_filename.GetOverwrittenAddr())(audio, handle, path, flags, sound);
	}

	static void __fastcall Dispatch(void* group, void*, TESObjectREFR* actor,
		float previous, float current, void* sequence)
	{
		uint32_t outer = s_actor;
		s_actor = actor ? actor->refID : 0;
		((void(__thiscall*)(void*, TESObjectREFR*, float, float, void*))
				s_dispatch.GetOverwrittenAddr())(group, actor, previous, current, sequence);
		s_actor = outer;
	}

	static void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		//playsounds thiscall(actor, previous, current, sequence), filename thiscall(handle, path, flags, sound)
		if (*(uint8_t*)kDispatchCall != 0xE8 || *(uint8_t*)kFilenameCall != 0xE8) {
			Log("hoof material: native call sites changed, generic playback retained");
			return;
		}
		if (!s_dispatch.ReplaceCall(kDispatchCall, (uint32_t)Dispatch)) return;
		if (!s_filename.ReplaceCall(kFilenameCall, (uint32_t)Filename)) {
			WriteRelCall(kDispatchCall, s_dispatch.GetOverwrittenAddr());
			Log("hoof material: native filename hook failed, dispatch rolled back");
			return;
		}
		s_installed = true;
		Log("hoof material: chained dispatch %08X filename %08X",
			s_dispatch.GetOverwrittenAddr(), s_filename.GetOverwrittenAddr());
	}

	void Bind(TESSound* sound)
	{
		s_form.store(0, std::memory_order_relaxed);
		for (unsigned slot = 0; slot < kSlots; ++slot) Clear(slot);
		if (!sound) return;
		InitHooks();
		uint32_t available = 0;
		for (unsigned bank = 1; bank < kBanks; ++bank) {
			bool ready = true;
			for (const char* path : kPaths[bank - 1]) {
				uint32_t attributes = GetFileAttributesA(path);
				ready &= attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
			}
			if (ready) available |= 1u << bank;
			Log("hoof material: %s %s", kNames[bank], ready ? "ready" : "missing, generic fallback");
		}
		s_available.store(s_installed ? available : 0, std::memory_order_relaxed);
		s_form.store(sound->refID, std::memory_order_relaxed);
	}

	bool Initialize(uint32_t actor, TESSound* sound, Sound& handle, uint32_t flags)
	{
		if (!sound || sound->refID != s_form.load(std::memory_order_relaxed)) return false;
		const char* path = Path(actor, false);
		if (!path) return false;
		//the sdk filename wrapper drops the source form and its attenuation callback
		ThisCall<Sound*>(kSoundByFilename, BSAudioManager::Get(), &handle, path, flags, sound);
		return handle.soundKey != ~0u;
	}
}
