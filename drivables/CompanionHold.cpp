#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "CompanionHold.h"
#include "CompanionHoldPolicy.h"
#include "CompanionPassenger.h"
#include "SeatOccupancy.h"
#include "RaceTravel.h"
#include "ReferenceMoveApi.h"
#include "SceneApi.h"
#include "Log.h"

namespace Drivables::CompanionHold {
	constexpr unsigned kMaxHeld = 8;
	constexpr float kPollInterval = 0.5f;

	struct Held {
		UInt32 actor = 0, base = 0, origin = 0;
	};

	static_assert(sizeof(Held) == 12);
	static Held s_held[kMaxHeld];
	static bool s_logged[kMaxHeld];
	static float s_poll = 0;

	static Actor* ResolveActor(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		return form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
	}

	static Held* Find(UInt32 actor)
	{
		for (Held& held : s_held)
			if (held.actor == actor) return &held;
		return nullptr;
	}

	static unsigned Index(const Held& held) { return unsigned(&held - s_held); }

	//the native enable and disable queues, the sdk exposes only the disable half
	static void Shown(TESObjectREFR* ref, bool shown)
	{
		CdeclCall<void>(0x5AA5D0, ref);
		if (shown) CdeclCall<void>(0x5AA580, ref);
		else CdeclCall<void>(0x5AA500, ref, false);
	}

	static CompanionHoldPolicy::Verdict Judge(const Held& held, Actor* actor)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		CompanionHoldPolicy::Facts facts;
		facts.actor = actor && !actor->IsDeleted() && actor->baseForm && actor->baseForm->refID == held.base;
		facts.dead = facts.actor && actor->GetDead();
		facts.teammate = facts.actor && actor->isTeammate;
		facts.playerDead = !pc || pc->GetDead();
		facts.originKept = RaceTravel::KeepsOrigin(held.origin);
		facts.seated = SeatOccupancy::IsSeatedOccupant(held.actor);
		return CompanionHoldPolicy::Decide(facts);
	}

	//a released companion that still follows comes back beside the player before it is shown
	static void Drop(Held& held, const char* reason)
	{
		Held old = held;
		held = {};
		s_logged[Index(held)] = false;
		Actor* actor = ResolveActor(old.actor);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		bool hidden = actor && !actor->IsDeleted() && actor->GetDisabled();
		bool follows = hidden && actor->isTeammate && !actor->GetDead() && pc && !pc->GetDead();
		if (follows) MoveToRef(actor, pc, 0, 0, 0);
		if (hidden) Shown(actor, true);
		Log("companion hold: %08X released from %08X, %s%s", old.actor, old.origin, reason,
			follows ? ", shown beside the player" : hidden ? ", shown where it stood"
														   : "");
	}

	static void Apply(Held& held)
	{
		if (!held.actor) return;
		Actor* actor = ResolveActor(held.actor);
		CompanionHoldPolicy::Verdict verdict = Judge(held, actor);
		if (verdict.step == CompanionHoldPolicy::Step::Release) {
			Drop(held, verdict.why);
			return;
		}
		if (verdict.step == CompanionHoldPolicy::Step::Wait || actor->GetDisabled()) return;
		Shown(actor, false);
		unsigned index = Index(held);
		if (s_logged[index]) return;
		s_logged[index] = true;
		Log("companion hold: %08X hidden at %08X", held.actor, held.origin);
	}

	void Begin(unsigned long origin, const char* reason)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !origin) return;
		//selection keeps only ids, nothing from the engine list spans the queue calls
		UInt32 found[kMaxHeld] = {}, bases[kMaxHeld] = {};
		unsigned count = 0;
		bool overflow = false;
		for (auto it = pc->teammates.Begin(); (bool)it; ++it) {
			TESObjectREFR* ref = it.Get();
			if (!ref || ref == pc || !ref->IsActor()) continue;
			Actor* actor = static_cast<Actor*>(ref);
			if (actor->GetDead() || !actor->isTeammate || !actor->baseForm || !TeammatePresent(actor)) continue;
			bool seen = false;
			for (unsigned i = 0; i < count; ++i) seen |= found[i] == actor->refID;
			if (seen) continue;
			if (count == kMaxHeld) {
				overflow = true;
				break;
			}
			bases[count] = actor->baseForm->refID;
			found[count++] = actor->refID;
		}
		if (overflow) Log("companion hold: more than %u companions present, the rest keep following", kMaxHeld);
		if (!count) Log("companion hold: nobody present to wait for the %s", reason);
		for (unsigned i = 0; i < count; ++i) {
			Held* held = Find(found[i]);
			if (!held) held = Find(0);
			if (!held) {
				Log("companion hold: %08X keeps following, every hold is taken", found[i]);
				continue;
			}
			bool seated = SeatOccupancy::IsSeatedOccupant(found[i]);
			Actor* actor = ResolveActor(found[i]);
			Log("companion hold: %08X '%s' waits hidden at %08X for the %s%s", found[i], actor ? actor->GetName() : "",
				UInt32(origin), reason, seated ? " once out of the ride" : "");
			*held = {found[i], bases[i], UInt32(origin)};
			s_logged[Index(*held)] = false;
			Apply(*held);
		}
		s_poll = kPollInterval;
	}

	void Settle()
	{
		for (Held& held : s_held) Apply(held);
		s_poll = kPollInterval;
	}

	void Release(unsigned long origin, const char* reason)
	{
		for (Held& held : s_held)
			if (held.actor && held.origin == origin) Drop(held, reason);
	}

	void End(const char* reason)
	{
		for (Held& held : s_held)
			if (held.actor) Drop(held, reason);
	}

	void Update(float dt)
	{
		s_poll -= dt;
		if (s_poll > 0) return;
		s_poll = kPollInterval;
		for (Held& held : s_held) Apply(held);
	}

	void Reset()
	{
		for (Held& held : s_held) held = {};
		for (bool& logged : s_logged) logged = false;
		s_poll = 0;
	}

	void Save(NVSESerializationInterface* ser)
	{
		Held held[kMaxHeld];
		UInt32 count = 0;
		for (const Held& entry : s_held)
			if (entry.actor) held[count++] = entry;
		if (!count || !ser->OpenRecord('DRCH', 1)) return;
		ser->WriteRecordData(&count, sizeof count);
		ser->WriteRecordData(held, sizeof(Held) * count);
	}

	void Load(NVSESerializationInterface* ser, unsigned long version, unsigned long length)
	{
		UInt32 count = 0;
		Held held[kMaxHeld];
		if (version != 1 || length < sizeof count || ser->ReadRecordData(&count, sizeof count) != sizeof count
			|| count > kMaxHeld || length != sizeof count + count * sizeof(Held))
			return;
		if (count && ser->ReadRecordData(held, count * sizeof(Held)) != count * sizeof(Held)) return;
		unsigned kept = 0;
		for (unsigned i = 0; i < count; ++i) {
			Held entry = held[i];
			if (!ser->ResolveRefID(entry.actor, &entry.actor) || !ser->ResolveRefID(entry.base, &entry.base)
				|| !ser->ResolveRefID(entry.origin, &entry.origin))
				continue;
			s_held[kept++] = entry;
			Log("companion hold: %08X restored at %08X", entry.actor, entry.origin);
		}
		s_poll = 0;
	}
}
