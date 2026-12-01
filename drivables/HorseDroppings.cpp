#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "HorseDroppings.h"
#include "HorseDroppingsPolicy.h"
#include "HorseCrap.h"
#include "HorseMount.h"
#include "HorseAppearance.h"
#include "Config.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables { extern Config s_cfgGlobal; }
namespace Drivables::HorseDroppings
{
	constexpr unsigned kSlots = 64;
	struct Slot { UInt32 id = 0; std::uint32_t random = 0; HorseDroppingsPolicy::State policy; bool loaded = false; const void* root = nullptr; UInt32 cell = 0; };
	static Slot s_slots[kSlots];
	static unsigned s_epoch = 0;
	static bool s_busy = false;
	static float Interval(Slot& slot)
	{
		float minimum = s_cfgGlobal.horseDroppingsMinSeconds, maximum = s_cfgGlobal.horseDroppingsMaxSeconds;
		if (!std::isfinite(minimum) || minimum < 30 || minimum > 7200) minimum = 240;
		if (!std::isfinite(maximum) || maximum < minimum || maximum > 7200) maximum = std::fmax(480.f, minimum);
		return HorseDroppingsPolicy::Interval(slot.random, minimum, maximum);
	}
	void Observe(unsigned id)
	{
		if (!id) return;
		Slot* empty = nullptr;
		for (auto& slot : s_slots) {
			if (slot.id == id) return;
			if (!slot.id && !empty) empty = &slot;
		}
		if (empty) {
			empty->id = id;
			empty->random = id ^ GetTickCount() ^ 0x9E3779B9u;
			empty->policy.remaining = Interval(*empty);
		}
	}
	void Completed(unsigned id)
	{
		for (auto& slot : s_slots) if (slot.id == id) {
			slot.policy.remaining = Interval(slot);
			slot.policy.pending = 0;
			Log("horse droppings: %08X next ambient %.1fs", id, slot.policy.remaining);
			return;
		}
	}
	void Update(float dt, bool gameplay)
	{
		if (s_busy || !gameplay || !std::isfinite(dt) || dt <= 0) return;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		if (dt > .1f) dt = .1f;
		unsigned epoch = s_epoch;
		for (auto& slot : s_slots) {
			if (!slot.id) continue;
			auto* form = LookupForm(slot.id);
			auto* horse = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!horse || horse->IsDeleted() || !horse->baseForm || !HorseAppearance::IsBase(horse->baseForm->refID)) { slot = {}; continue; }
			if (!horse->GetRefNiNode() || !horse->parentCell || horse->GetDisabled()) {
				slot.policy.pending = 0; slot.loaded = false; continue;
			}
			const void* root = horse->GetRefNiNode();
			UInt32 cell = horse->parentCell->refID;
			if (slot.root != root || slot.cell != cell) { slot.policy.pending = 0; slot.loaded = false; }
			slot.root = root; slot.cell = cell;
			auto ride = HorseMount::ReactionState(slot.id);
			auto* player = PlayerCharacter::GetSingleton();
			auto* riderForm = ride.rider ? LookupForm(ride.rider) : nullptr;
			auto* rider = riderForm && riderForm->IsActor() ? (Actor*)riderForm : nullptr;
			//Actor::IsInCombat deliberately returns false for the player; use its SDK field
			bool combat = horse->IsInCombat(false) || (rider && (rider == player ? player->pcInCombat : rider->IsInCombat(false)));
			bool cancelled = horse->GetDead() || horse->inWater || horse->isSwimming;
			bool busy = HorseCrap::Busy(slot.id);
			if (!slot.loaded) {
				//an unloaded combat edge was not observed; seed without another encounter roll
				if (combat) { slot.policy.encounter = true; slot.policy.seen = true; }
				slot.loaded = true;
			}
			bool edge = HorseDroppingsPolicy::Combat(slot.policy, combat, dt);
			if (edge) {
				unsigned roll = HorseDroppingsPolicy::Percentile(slot.random);
				HorseDroppingsPolicy::Roll(slot.policy, roll, busy, cancelled);
				Log("horse droppings: %08X combat roll %u/100 %s rider %08X busy %u", slot.id, roll,
					HorseDroppingsPolicy::Win(roll) ? "success" : "miss", ride.rider, busy ? 1u : 0u);
			}
			bool due = HorseDroppingsPolicy::Step(slot.policy, dt, !cancelled && HorseMount::CanCrap(horse), busy, cancelled);
			if (!due) continue;
			bool requested = HorseCrap::Request(horse);
			if (epoch != s_epoch) return;
			if (requested) { slot.policy.pending = 0; slot.policy.remaining = Interval(slot); }
		}
	}
	void Save(NVSESerializationInterface* ser)
	{
		if (!ser || !ser->OpenRecord('HDRP', 1)) return;
		for (const auto& slot : s_slots) if (slot.id) {
			ser->WriteRecord32(slot.id); ser->WriteRecord32(slot.random);
			ser->WriteRecordData(&slot.policy.remaining, sizeof(float));
			ser->WriteRecordData(&slot.policy.quiet, sizeof(float));
			ser->WriteRecord32((slot.policy.seen ? 1u : 0u) | (slot.policy.encounter ? 2u : 0u));
		}
	}
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!ser || version != 1 || length % 20 || length > kSlots*20) return;
		for (unsigned i = 0; i < length/20; ++i) {
			Slot row;
			unsigned saved = ser->ReadRecord32(), flags;
			row.random = ser->ReadRecord32();
			ser->ReadRecordData(&row.policy.remaining, sizeof(float));
			ser->ReadRecordData(&row.policy.quiet, sizeof(float));
			flags = ser->ReadRecord32();
			if (!ser->ResolveRefID(saved, &row.id) || !row.id || !row.random || flags > 3
				|| !std::isfinite(row.policy.remaining) || row.policy.remaining < 0 || row.policy.remaining > 7200
				|| !std::isfinite(row.policy.quiet) || row.policy.quiet < 0 || row.policy.quiet > 8) continue;
			row.policy.seen = (flags & 1) != 0; row.policy.encounter = (flags & 2) != 0;
			bool duplicate = false;
			for (const auto& slot : s_slots) if (slot.id == row.id) duplicate = true;
			if (!duplicate) for (auto& slot : s_slots) if (!slot.id) { slot = row; break; }
		}
	}
	void Reset() { ++s_epoch; for (auto& slot : s_slots) slot = {}; }
}
