#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "HorseHoofTrace.h"
#include "LivingMount.h"
#include "Log.h"
#include <atomic>
#include <cmath>
#include <cstring>

namespace HorseHoofTrace
{
	static_assert(std::atomic<unsigned>::is_always_lock_free);
	struct Slot
	{
		std::atomic<unsigned> actor{0};
		std::atomic<unsigned> nativeUpdates{0}, nativeTriggers{0}, nativeRange{0};
		std::atomic<unsigned> nativeUnresolved{0}, nativeRejected{0}, nativeQueued{0};
		std::atomic<unsigned> nativeForm{0}, nativeKey{~0u};
		unsigned direct[kOutcomeCount] = {};
		unsigned frames = 0, fast = 0, ground = 0, blocked = 0, contacts = 0;
		unsigned group = 0;
		float elapsed = 0, frequency = 0;
		Playback last;
	};
	static Slot s_slots[kSlots];
	static CallDetour s_dispatch, s_range, s_play;
	static bool s_installed = false;

	struct Context
	{
		Slot* slot = nullptr;
		unsigned actor = 0;
		bool hoof = false;
	};
	static thread_local Context* s_context = nullptr;

	static Slot* CurrentSlot()
	{
		Context* context = s_context;
		return context && context->slot
			&& context->slot->actor.load(std::memory_order_relaxed) == context->actor
			? context->slot : nullptr;
	}

	static void __fastcall Dispatch(void* group, void*, TESObjectREFR* actor,
		float previous, float current, void* sequence)
	{
		Context context;
		if (actor) {
			context.actor = actor->refID;
			for (Slot& slot : s_slots) {
				if (context.actor && slot.actor.load(std::memory_order_relaxed) == context.actor) {
					context.slot = &slot;
					slot.nativeUpdates.fetch_add(1, std::memory_order_relaxed);
					break;
				}
			}
		}
		//the native dispatcher can reenter through another plugin; each call owns its context.
		Context* outer = s_context;
		s_context = &context;
		((void(__thiscall*)(void*, TESObjectREFR*, float, float, void*))
			s_dispatch.GetOverwrittenAddr())(group, actor, previous, current, sequence);
		s_context = outer;
	}

	static bool __cdecl Range(TESSound* sound, float x, float y, float z, float scale)
	{
		Slot* slot = CurrentSlot();
		const char* editorID = slot && sound ? sound->GetEditorID() : nullptr;
		bool hoof = editorID && !_stricmp(editorID, "DrvHorseFootstep");
		if (s_context) s_context->hoof = false;
		unsigned form = hoof ? sound->refID : 0;
		bool accepted = ((bool(__cdecl*)(TESSound*, float, float, float, float))
			s_range.GetOverwrittenAddr())(sound, x, y, z, scale);
		if (hoof && CurrentSlot() == slot) {
			s_context->hoof = accepted;
			slot->nativeTriggers.fetch_add(1, std::memory_order_relaxed);
			slot->nativeForm.store(form, std::memory_order_relaxed);
			if (!accepted) slot->nativeRange.fetch_add(1, std::memory_order_relaxed);
		}
		return accepted;
	}

	static bool __fastcall Play(Sound* handle, void*, bool immediate)
	{
		Slot* slot = CurrentSlot();
		bool hoof = slot && s_context->hoof;
		if (s_context) s_context->hoof = false;
		unsigned key = hoof ? handle->soundKey : ~0u;
		bool accepted = ((bool(__thiscall*)(Sound*, bool))s_play.GetOverwrittenAddr())(
			handle, immediate);
		if (hoof && CurrentSlot() == slot) {
			slot->nativeKey.store(key, std::memory_order_relaxed);
			if (key == ~0u) slot->nativeUnresolved.fetch_add(1, std::memory_order_relaxed);
			else if (accepted) slot->nativeQueued.fetch_add(1, std::memory_order_relaxed);
			else slot->nativeRejected.fetch_add(1, std::memory_order_relaxed);
		}
		return accepted;
	}

	static void Flush(Slot& slot, unsigned actor, const char* reason)
	{
		unsigned updates = slot.nativeUpdates.exchange(0, std::memory_order_relaxed);
		unsigned triggers = slot.nativeTriggers.exchange(0, std::memory_order_relaxed);
		unsigned range = slot.nativeRange.exchange(0, std::memory_order_relaxed);
		unsigned unresolved = slot.nativeUnresolved.exchange(0, std::memory_order_relaxed);
		unsigned rejected = slot.nativeRejected.exchange(0, std::memory_order_relaxed);
		unsigned queued = slot.nativeQueued.exchange(0, std::memory_order_relaxed);
		if (slot.frames || updates || triggers) {
			Log("hoof trace: horse %08X %s %.2fs gait %u freq %.2f frames %u fast %u ground %u blocked %u contacts %u; direct queued %u rejected %u unresolved %u range %u no-slot %u no-sound %u no-node %u invalid %u form %08X key %08X node-offset %.1f; native hooked %u updates %u triggers %u queued %u rejected %u unresolved %u range %u form %08X key %08X",
				actor, reason, slot.elapsed, slot.group, slot.frequency, slot.frames,
				slot.fast, slot.ground, slot.blocked, slot.contacts,
				slot.direct[kQueued], slot.direct[kRejected], slot.direct[kUnresolved],
				slot.direct[kOutOfRange], slot.direct[kMissingSlot], slot.direct[kMissingSound], slot.direct[kNoNode],
				slot.direct[kInvalidActor], slot.last.form, slot.last.key, slot.last.nodeOffset,
				s_installed ? 1u : 0u, updates, triggers, queued, rejected, unresolved, range,
				slot.nativeForm.load(std::memory_order_relaxed), slot.nativeKey.load(std::memory_order_relaxed));
		}
		for (unsigned& count : slot.direct) count = 0;
		slot.frames = slot.fast = slot.ground = slot.blocked = slot.contacts = 0;
		slot.elapsed = 0;
		slot.last = Playback();
	}

	void Reset(unsigned actorID)
	{
		if (!actorID) return;
		for (Slot& slot : s_slots) {
			if (slot.actor.load(std::memory_order_relaxed) != actorID) continue;
			slot.actor.store(0, std::memory_order_relaxed);
			Flush(slot, actorID, "reset");
			slot.nativeForm.store(0, std::memory_order_relaxed);
			slot.nativeKey.store(~0u, std::memory_order_relaxed);
		}
	}

	void Frame(unsigned index, unsigned actorID, unsigned group, float frequency,
		bool grounded, bool blocked, unsigned contacts, const Playback& playback, float dt)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (index >= kSlots || !actorID || !std::isfinite(dt) || dt <= 0) return;
		Slot& slot = s_slots[index];
		unsigned old = slot.actor.load(std::memory_order_relaxed);
		if (old != actorID) {
			if (old) Reset(old);
			slot.actor.store(actorID, std::memory_order_relaxed);
		}
		slot.frames++;
		slot.fast += LivingMount::IsCanterGroup(group)
			|| LivingMount::IsGallopGroup(group) || LivingMount::IsSprintGroup(group);
		slot.ground += grounded;
		slot.blocked += blocked;
		slot.contacts += contacts;
		slot.group = group;
		slot.frequency = frequency;
		if (playback.outcome > kNone && playback.outcome < kOutcomeCount) {
			slot.direct[playback.outcome]++;
			slot.last = playback;
		}
		slot.elapsed += dt;
		if (slot.elapsed >= 2.0f) Flush(slot, actorID, "sample");
	}

	void InitHooks()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		struct Site { CallDetour* detour; UInt32 address, replacement; };
		Site sites[] = {
			{ &s_dispatch, 0x493681, (UInt32)Dispatch },
			{ &s_range, 0x5F2CF1, (UInt32)Range },
			{ &s_play, 0x5F2E94, (UInt32)Play }
		};
		//validate every site before installing any observer; each detour chains its own target.
		for (const Site& site : sites) {
			if (*(UInt8*)site.address != 0xE8) {
				Log("hoof trace: native observers unavailable, expected call site %08X changed", site.address);
				return;
			}
		}
		for (unsigned i = 0; i < sizeof(sites) / sizeof(sites[0]); ++i) {
			if (sites[i].detour->ReplaceCall(sites[i].address, sites[i].replacement)) continue;
			for (unsigned j = 0; j < i; ++j)
				WriteRelCall(sites[j].address, sites[j].detour->GetOverwrittenAddr());
			Log("hoof trace: native observers rolled back after call site %08X changed", sites[i].address);
			return;
		}
		s_installed = true;
		Log("hoof trace: native observers chained dispatch %08X range %08X play %08X",
			s_dispatch.GetOverwrittenAddr(), s_range.GetOverwrittenAddr(), s_play.GetOverwrittenAddr());
	}
}
