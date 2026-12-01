#include "nvse/GameAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "internal/HavokContactEvent.h"
#include "../dynamics/HopperDynamics.h"
#include "HopperContactSound.h"
#include "Log.h"
#include <cstddef>
#include <cmath>

namespace Drivables::HopperContactSound
{
	//0x623CB0 FOCollisionListener::contactPointAddedCallback calls cdecl PlayCollisionSound 0x837550 from havok workers
	constexpr UInt32 kPlaySite = 0x623EDE;
	constexpr UInt32 kEventLoad = 0x623CBA;
	constexpr UInt32 kSoundPush = 0x623EDA;
	//ImpactMixer::PlayCollisionSound converts the sound speed to metres per second with this
	constexpr float kSpeedToMetres = 0.01428749971091747f;
	constexpr DWORD kLeaseMs = 250;
	constexpr DWORD kReportMs = 5000;
	constexpr unsigned kSlots = 16;

	struct CollisionSound
	{
		float position[3];
		float speed;
		float unk10;
		UInt8 material[2];
		UInt8 pad16[2];
		UInt32 product;
		void* object[2];
	};
	static_assert(offsetof(CollisionSound, speed) == 0x0C);
	static_assert(offsetof(CollisionSound, material) == 0x14);
	static_assert(offsetof(CollisionSound, object) == 0x1C);
	//the sound is the listener's local at ebp-0x24, its event argument sits at ebp+8
	constexpr std::ptrdiff_t kEventFromSound = 0x24 + 8;

	struct Slot
	{
		volatile LONG object;
		volatile float ceiling;
		volatile DWORD expires;
		volatile LONG contacts;
		volatile float contactSpeed;
	};
	static Slot s_slots[kSlots] = {};
	static volatile LONG s_muted = 0;
	static volatile float s_lastSpeed = 0;
	static LONG s_reported = 0;
	static DWORD s_reportAt = 0;
	static CallDetour s_detour;
	static void(__cdecl* s_original)(CollisionSound*) = nullptr;

	static Slot* Leased(const void* object, DWORD now)
	{
		if (!object) return nullptr;
		for (Slot& slot : s_slots) {
			if (slot.object != (LONG)object) continue;
			return (LONG)(slot.expires - now) > 0 ? &slot : nullptr;
		}
		return nullptr;
	}

	//no logging, locks or form access, this runs inside the solver's contact callback
	static void __cdecl PlayHook(CollisionSound* sound)
	{
		if (sound && std::isfinite(sound->speed)) {
			DWORD now = GetTickCount();
			Slot* slot = Leased(sound->object[0], now);
			if (!slot) slot = Leased(sound->object[1], now);
			auto event = slot ? *(const HavokContact::AddedEventPrefix* const*)((const UInt8*)sound + kEventFromSound) : nullptr;
			float speed = sound->speed * kSpeedToMetres;
			if (event && event->point && std::isfinite(event->point->normal[2])
				&& std::fabs(event->point->normal[2]) >= HopperDynamics::kLandingNormalZ) {
				slot->contactSpeed = speed;
				InterlockedIncrement(&slot->contacts);
			}
			if (event && event->point && HopperDynamics::QuietContact(speed, event->point->normal[2], slot->ceiling)) {
				s_lastSpeed = speed;
				InterlockedIncrement(&s_muted);
				return;
			}
		}
		s_original(sound);
	}

	void InitHooks()
	{
		if (s_original) return;
		//itr-nvse detours the listener entry, the frame checks below still prove the layout
		const UInt8 eventLoad[] = { 0x8B, 0x45, 0x08 };
		const UInt8 soundPush[] = { 0x8D, 0x55, 0xDC, 0x52 };
		if (memcmp((void*)kEventLoad, eventLoad, sizeof(eventLoad))
			|| memcmp((void*)kSoundPush, soundPush, sizeof(soundPush))
			|| !s_detour.ReplaceCall(kPlaySite, (UInt32)PlayHook)) {
			Log("hopper contact sound: collision listener frame differs, native landing sounds unchanged");
			return;
		}
		s_original = (void(__cdecl*)(CollisionSound*))s_detour.GetOverwrittenAddr();
		Log("hopper contact sound: routine landing filter ready, original %08X", s_detour.GetOverwrittenAddr());
	}

	void Lease(UInt8* worldObject, float hopVelocity)
	{
		if (!s_original || !worldObject) return;
		DWORD now = GetTickCount();
		float ceiling = HopperDynamics::RoutineLandingSpeed(hopVelocity);
		Slot* target = nullptr;
		for (Slot& slot : s_slots) {
			if (slot.object == (LONG)worldObject) { target = &slot; break; }
			if (!target && (LONG)(slot.expires - now) <= 0) target = &slot;
		}
		if (!target) return;
		if (target->object != (LONG)worldObject) {
			InterlockedExchange(&target->object, 0);
			target->ceiling = ceiling;
			target->expires = now + kLeaseMs;
			target->contacts = 0;
			target->contactSpeed = 0;
			InterlockedExchange(&target->object, (LONG)worldObject);
		}
		else {
			target->ceiling = ceiling;
			target->expires = now + kLeaseMs;
		}
		LONG muted = s_muted;
		if (muted != s_reported && (LONG)(now - s_reportAt) >= 0) {
			Log("hopper contact sound: %ld native landing sounds muted, last %.1fm/s under %.1fm/s",
				muted - s_reported, s_lastSpeed, ceiling);
			s_reported = muted;
			s_reportAt = now + kReportMs;
		}
	}

	bool Contacts(UInt8* worldObject, int& count, float& speed)
	{
		if (!s_original || !worldObject) return false;
		for (Slot& slot : s_slots) {
			if (slot.object != (LONG)worldObject) continue;
			count = (int)slot.contacts;
			speed = slot.contactSpeed;
			return true;
		}
		return false;
	}
}
