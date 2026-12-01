#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "HordeBuggy.h"
#include "RideApi.h"
#include "Racing.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "Log.h"
#include <cmath>

namespace Drivables { struct Config; Config* ProfileForForm(UInt32 base); }

namespace Drivables::HordeBuggy
{
	constexpr UInt32 kBuggy = 0x000ADB;
	constexpr float kTimeout = 20.0f, kRetry = 0.5f;
	enum class Phase { Idle, Preparing, Mounting, Ready, Failed };
	static Phase s_phase = Phase::Idle;
	static UInt32 s_ref = 0, s_base = 0, s_epoch = 0;
	static float s_time = 0, s_retry = 0;
	static bool s_updating = false, s_dismountRequested = false;

	static TESObjectREFR* Ref()
	{
		TESForm* form = s_ref ? LookupForm(s_ref) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() && ref->baseForm && ref->baseForm->refID == s_base ? ref : nullptr;
	}

	bool Available()
	{
		UInt32 base = Racing::ResolveForm("New Vegas Drivables.esm", kBuggy);
		return base && LookupForm(base) && ProfileForForm(base);
	}

	void Begin() { ++s_epoch; s_phase = Phase::Preparing; s_time = s_retry = 0; s_dismountRequested = false; }
	bool OwnsVehicle() { return s_ref != 0; }
	bool Destroyed() { return s_phase == Phase::Ready && (!Ref() || VehicleHealth(s_ref) <= 0); }
	bool Ready() { return s_phase == Phase::Ready && Ref() && GetPlayerVehicle() == s_ref; }
	bool Failed() { return s_phase == Phase::Failed; }
	void Cancel() { ++s_epoch; s_phase = Phase::Idle; }

	static void Retire()
	{
		TESObjectREFR* ref = Ref();
		s_ref = s_base = 0;
		if (ref) SafeDeleteSpawnedRef(ref);
	}

	static void Step(float dt, bool playing, bool here, bool travelling)
	{
		if (!playing || travelling || !std::isfinite(dt) || dt <= 0) return;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		//same-world moveto queues a position request before the world id changes (if at all).
		if (!player || player->posRequest) return;
		if (!here) {
			if (s_ref && !VehicleBusy(s_ref) && GetPlayerVehicle() != s_ref) Retire();
			return;
		}
		if (s_phase != Phase::Preparing && s_phase != Phase::Mounting) return;
		unsigned epoch = s_epoch;
		s_time += dt;
		if (s_time > kTimeout) { s_phase = Phase::Failed; Log("horde buggy: boarding timed out ref %08X", s_ref); return; }
		if (s_phase == Phase::Preparing) {
			UInt32 ridden = GetPlayerVehicle();
			if (ridden) {
				if (!s_dismountRequested) { s_dismountRequested = true; DismountPlayer(); }
				return;
			}
			if (s_ref) {
				if (VehicleBusy(s_ref)) return;
				Retire();
				if (epoch != s_epoch) return;
			}
			if (!Ref()) {
				s_ref = 0;
				s_base = Racing::ResolveForm("New Vegas Drivables.esm", kBuggy);
				UInt32 spawned = SpawnVehicle(s_base, PlayerCharacter::GetSingleton());
				if (epoch != s_epoch) return;
				s_ref = spawned;
				if (!Ref()) { s_phase = Phase::Failed; Log("horde buggy: spawn failed base %08X", s_base); return; }
			}
			bool fuelled = RefuelVehicle(s_ref);
			if (epoch != s_epoch) return;
			bool repaired = RepairVehicle(s_ref);
			if (epoch != s_epoch) return;
			if (!fuelled || !repaired) { s_phase = Phase::Failed; Log("horde buggy: supply failed ref %08X fuel %u repair %u", s_ref, fuelled, repaired); return; }
			s_phase = Phase::Mounting;
			Log("horde buggy: prepared ref %08X base %08X", s_ref, s_base);
		}
		if (GetPlayerVehicle() == s_ref) { s_phase = Phase::Ready; Log("horde buggy: seated %08X", s_ref); return; }
		s_retry -= dt;
		if (s_retry > 0) return;
		s_retry = kRetry;
		TESObjectREFR* ref = Ref();
		if (ref && ref->GetRefNiNode() && !VehicleBusy(s_ref)) MountPlayerOn(s_ref);
	}

	void Update(float dt, bool playing, bool here, bool travelling)
	{
		if (s_updating) return;
		s_updating = true;
		Step(dt, playing, here, travelling);
		s_updating = false;
	}

	void Reset()
	{
		++s_epoch;
		s_phase = Phase::Idle; s_ref = s_base = 0; s_time = s_retry = 0; s_dismountRequested = false;
	}
}
