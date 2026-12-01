#include "nvse/PluginAPI.h"
#include "RaceRewards.h"
#include "RaceTravel.h"
#include "VehicleProfiles.h"
#include "VehicleDelivery.h"
#include "VehicleAccess.h"
#include "VehicleAwards.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "HorseOwnershipPolicy.h"
#include "Log.h"

namespace Drivables::RaceRewards
{
	enum State : UInt8 { Locked, Available, Claimed, Invalid = 0xFF };
	constexpr unsigned kFormulaBase = 0xBBB;
	constexpr unsigned kFormulaRed = 0xBBD, kFormulaGreen = 0xBBE, kFormulaRusty = 0xBBF;
	static State s_state = Locked, s_before = Locked;
	static bool s_loading, s_claiming;
	static unsigned s_generation;
	static HorseOwnershipPolicy::LoadState s_load;

	bool IsFormula(unsigned base)
	{
		unsigned low = BuiltinVehicleLow(base);
		return low == kFormulaBase || low == kFormulaRed || low == kFormulaGreen || low == kFormulaRusty;
	}

	const char* Refusal(unsigned base)
	{
		if (!IsFormula(base)) return nullptr;
		if (s_loading || s_claiming) return "PRIZE CLAIM BUSY";
		switch (s_state) {
		case Locked: return "WIN A RACE TO UNLOCK";
		case Claimed: return "FORMULA RACER ALREADY CLAIMED";
		case Invalid: return "RACE REWARD SAVE DATA INVALID";
		default: return nullptr;
		}
	}

	const char* Status(unsigned base)
	{
		if (!IsFormula(base)) return nullptr;
		const char* refusal = Refusal(base);
		return refusal ? refusal : "RACE PRIZE - ONE FREE FORMULA RACER";
	}

	bool RecordFinish(bool finished, bool dnf, unsigned place, unsigned entrants)
	{
		if (s_loading || s_state != Locked || !finished || dnf || place != 1 || entrants < 2) return false;
		s_state = Available;
		VehicleAwards::Notify(VehicleAwards::Formula);
		Log("race reward: first win unlocked Formula Racer");
		return true;
	}

	unsigned Claim(unsigned base, const char** failure)
	{
		const char* ignored = nullptr;
		if (!failure) failure = &ignored;
		*failure = Refusal(base);
		if (*failure) return 0;
		if (!IsFormula(base)) { *failure = "NOT A RACE PRIZE"; return 0; }
		if (RaceTravel::Busy()) { *failure = "FINISH TRAVELLING BEFORE CLAIMING"; return 0; }
		if (Racing::LoadedCourse() || RaceTravel::InPlainWorld()) {
			*failure = "RETURN FROM THE RACE TO CLAIM YOUR PRIZE"; return 0;
		}
		//reserve before delivery: callbacks must not issue a second car or save an unused claim
		unsigned generation = s_generation;
		s_claiming = true;
		s_state = Claimed;
		unsigned ref = VehicleDelivery::DeliverReward(base, failure);
		if (generation != s_generation) {
			*failure = "WORLD CHANGED DURING CLAIM";
			return 0;
		}
		if (ref) {
			bool acquired = VehicleAccess::GiveToPlayer(ref);
			if (generation != s_generation) {
				*failure = "WORLD CHANGED DURING CLAIM";
				return 0;
			}
			if (!acquired) {
				TESForm* form = LookupForm(ref);
				TESObjectREFR* created = form && form->typeID == kFormType_TESObjectREFR ? static_cast<TESObjectREFR*>(form) : nullptr;
				bool removed = created && created->baseForm && created->baseForm->refID == base && SafeDeleteSpawnedRef(created);
				if (generation != s_generation) {
					*failure = "WORLD CHANGED DURING CLAIM";
					return 0;
				}
				if (removed) s_state = Available;
				s_claiming = false;
				*failure = removed ? "GARAGE REGISTRATION FAILED - TRY AGAIN" : "AWARD DELIVERY FAILED - CLAIM HELD TO PREVENT DUPLICATION";
				return 0;
			}
			*failure = nullptr;
		}
		else s_state = Available;
		s_claiming = false;
		if (ref) Log("race reward: Formula Racer claimed as %08X", ref);
		return ref;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (ser->OpenRecord(kRecordType, 1)) ser->WriteRecord8(s_state);
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		UInt8 candidate = Invalid;
		if (!s_load.ClaimRecord() || version != 1 || length != 1
			|| ser->ReadRecordData(&candidate, 1) != 1 || candidate > Claimed) {
			s_state = Invalid;
			Log("race reward: rejected save record version %u length %u", version, length);
			return;
		}
		s_state = static_cast<State>(candidate);
	}

	void PrepareLoad()
	{
		++s_generation;
		s_claiming = false;
		s_load.CallbackStarted();
		s_state = Locked;
	}

	void OnWorldReset(bool loadingSave)
	{
		++s_generation;
		s_claiming = false;
		s_loading = loadingSave;
		if (loadingSave) { s_before = s_state; s_load.BeginAttempt(); }
		else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		++s_generation;
		s_claiming = false;
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) s_state = s_before;
		else if (action == HorseOwnershipPolicy::kLoadFinishClear) s_state = Locked;
		s_loading = false;
		if (succeeded && s_state == Available) VehicleAwards::Notify(VehicleAwards::Formula);
	}

	void ClearPersistent(bool loadingSave)
	{
		++s_generation;
		s_claiming = false;
		s_state = Locked;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_before = Locked;
		s_load.Reset();
	}
}
