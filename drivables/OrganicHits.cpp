#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "OrganicHits.h"
#include "OrganicHitsPolicy.h"
#include "VehicleProfiles.h"
#include "../audio/CueApi.h"
#include <windows.h>
#include <cmath>
#include <cstdio>

namespace Drivables::OrganicHits
{
	//a squish above kSquishSpeed, a crunch above kCrunchSpeed, the wet burst joins above
	//kBurstSpeed, never closer together than kGoreGapMs
	constexpr float kSquishSpeed = 1.5f, kCrunchSpeed = 6.0f, kBurstSpeed = 10.0f, kLoudSpeed = 20.0f;
	//a crowd leaning on a slow ride squishes often, so squishes keep their own wider gap
	constexpr ULONGLONG kGoreGapMs = 90, kSquishGapMs = 350;
	//the mod's own banks are authored by dropping wavs into these folders, an empty one falls
	//back to the vanilla sounds
	struct Bank { const char* folder; const char* const* fallback; unsigned fallbackCount; int present; unsigned next; };
	static const char* const kCrunchFallback[] = {
		"Data\\Sound\\fx\\fx\\melee\\sledge\\flesh\\",
		"Data\\Sound\\fx\\fx\\melee\\powerfist\\flesh\\",
		"Data\\Sound\\fx\\fx\\melee\\baseballbat\\flesh\\",
	};
	static const char* const kSplatFallback[] = { "Data\\Sound\\fx\\fx\\flinder\\body\\head\\" };
	static const char* const kSquishFallback[] = { "Data\\Sound\\fx\\wpn\\hand\\hit\\flesh\\" };
	static const char* const kClawFallback[] = { "Data\\Sound\\fx\\npc\\feralghoul\\attack\\", "Data\\Sound\\fx\\npc\\feralghoul\\swing\\" };
	static const char* const kKnockFallback[] = { "Data\\Sound\\fx\\phy\\metal\\vehicle_body_l\\" };
	static Bank s_crunch = { "Data\\Sound\\fx\\drivables\\gore\\crunch\\", kCrunchFallback, 3, -1, 0 };
	static Bank s_splat = { "Data\\Sound\\fx\\drivables\\gore\\splat\\", kSplatFallback, 1, -1, 0 };
	static Bank s_squish = { "Data\\Sound\\fx\\drivables\\gore\\squish\\", kSquishFallback, 1, -1, 0 };
	static Bank s_claw = { "Data\\Sound\\fx\\drivables\\gore\\claw\\", kClawFallback, 2, -1, 0 };
	static Bank s_knock = { "Data\\Sound\\fx\\drivables\\gore\\knock\\", kKnockFallback, 1, -1, 0 };

	static void Play(Bank& bank, float volume, const NiVector3& at)
	{
		if (bank.present < 0) {
			char pattern[MAX_PATH];
			snprintf(pattern, sizeof pattern, "%s*.wav", bank.folder);
			WIN32_FIND_DATAA found;
			HANDLE handle = FindFirstFileA(pattern, &found);
			bank.present = handle != INVALID_HANDLE_VALUE;
			if (handle != INVALID_HANDLE_VALUE) FindClose(handle);
		}
		const char* folder = bank.present ? bank.folder : bank.fallback[bank.next++ % bank.fallbackCount];
		PlayRandomFromFolder(folder, volume, &at);
	}

	struct Pending { UInt32 vehicleID; float mass; };
	constexpr unsigned kPendingSlots = 16;
	static Pending s_pending[kPendingSlots];
	static unsigned s_pendingCount = 0;
	static ULONGLONG s_lastGore = 0, s_lastSquish = 0;

	struct Budget {
		UInt32 vehicleID;
		LossBudget loss;
		ULONGLONG at;
	};
	static Budget s_budgets[kPendingSlots];

	float ActorMass(Actor* actor)
	{
		TESForm* base = actor ? actor->baseForm : nullptr;
		if (!base) return kHumanMass;
		bool creature = base->typeID == kFormType_Creature;
		return BodyMass(creature, creature ? ((TESCreature*)base)->type : 0, IsLivingMountActor(actor), actor->GetScale());
	}

	void Hit(UInt32 vehicleID, float victimMass, float speed, const NiVector3& at)
	{
		if (!vehicleID || victimMass <= 0) return;
		unsigned slot = 0;
		while (slot < s_pendingCount && s_pending[slot].vehicleID != vehicleID) slot++;
		if (slot == s_pendingCount) {
			if (s_pendingCount == kPendingSlots) return;
			s_pending[s_pendingCount++] = { vehicleID, 0 };
		}
		s_pending[slot].mass += victimMass * kMomentumShare;

		ULONGLONG now = GetTickCount64();
		if (speed < kSquishSpeed || now - s_lastGore < kGoreGapMs) return;
		if (speed < kCrunchSpeed) {
			if (now - s_lastSquish < kSquishGapMs) return;
			s_lastSquish = s_lastGore = now;
			Play(s_squish, 0.6f + 0.3f * (speed - kSquishSpeed) / (kCrunchSpeed - kSquishSpeed), at);
			return;
		}
		s_lastGore = now;
		float loud = speed >= kLoudSpeed ? 1.0f : 0.8f + 0.2f * (speed - kCrunchSpeed) / (kLoudSpeed - kCrunchSpeed);
		Play(s_crunch, loud, at);
		if (speed >= kBurstSpeed) Play(s_splat, 1.0f, at);
	}

	float Retain(UInt32 vehicleID, float vehicleMass, float struck)
	{
		ULONGLONG now = GetTickCount64();
		Budget* budget = nullptr;
		for (auto& entry : s_budgets) {
			if (entry.vehicleID == vehicleID) {
				budget = &entry;
				break;
			}
			if (!budget || !entry.vehicleID || (budget->vehicleID && entry.at < budget->at)) budget = &entry;
		}
		if (budget->vehicleID != vehicleID) *budget = {vehicleID, {}, now};
		float elapsed = (now - budget->at) * 0.001f;
		budget->at = now;
		return OrganicHits::Retain(budget->loss, vehicleMass, struck, elapsed);
	}

	float TakeMass(UInt32 vehicleID)
	{
		for (unsigned i = 0; i < s_pendingCount; i++) {
			if (s_pending[i].vehicleID != vehicleID) continue;
			float mass = s_pending[i].mass;
			s_pending[i] = s_pending[--s_pendingCount];
			return mass;
		}
		return 0;
	}

	void Claw(const NiVector3& at)
	{
		Play(s_claw, 0.9f, at);
		Play(s_knock, 0.7f, at);
	}

	void Reset()
	{
		s_pendingCount = 0;
		for (auto& budget : s_budgets) budget = {};
		//banks are looked for again after a load, so authored folders apply without a restart
		s_crunch.present = s_splat.present = s_squish.present = s_claw.present = s_knock.present = -1;
	}
}
