#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/RunOverPush.h"
#include "drivables/SceneApi.h"
#include "drivables/Config.h"
#include "drivables/ActorAnimationApi.h"
#include "drivables/Log.h"
#include "drivables/HorseFalls.h"
#include "drivables/HorsePetting.h"
#include "drivables/HorseStrike.h"
#include "drivables/HorseTethers.h"
#include "drivables/PedestrianImpact.h"
#include "drivables/SpikeRam.h"
#include "drivables/RideApi.h"
#include "drivables/VehicleProfiles.h"
#include <cmath>

namespace Drivables::RunOverPush {
	constexpr float kRiderMass = 80.0f;
	constexpr float kReach = 100.0f; //game units behind the body the ragdoll push comes from
	constexpr float kLift = 0.3f; //rise of the push line over its reach, the body clears the bonnet
	constexpr float kShoveTime = 0.3f; //seconds the controller push channel carries a shove
	constexpr float kWatchSeconds = 1.0f;
	constexpr UInt32 kAddr_ControllerPush = 0xC6D4D0; //thiscall(cc, NiVector3* dispGameUnits, float seconds)
	constexpr unsigned kWatchFrames = 10;
	constexpr unsigned kWatchSlots = 8;

	struct Watch {
		UInt32 refID;
		NiVector3 start;
		float launch, elapsed;
		unsigned frames;
		bool early;
	};

	static Watch s_watch[kWatchSlots];
	static unsigned s_watchCount = 0;

	float LaunchSpeed(float speedMS, float vehicleMass, float victimMass)
	{
		if (!std::isfinite(speedMS) || !std::isfinite(victimMass) || !(victimMass > 0)) return 0;
		float moving = (std::isfinite(vehicleMass) && vehicleMass > 0 ? vehicleMass : kRiderMass) + kRiderMass;
		return std::fabs(speedMS) * moving / (moving + victimMass);
	}

	void Strike(Actor* victim, TESObjectREFR* vehicle, float launchMS, float forwardX,
		float forwardY, bool ragdoll, const Config& c)
	{
		if (!victim || !victim->baseProcess || !std::isfinite(launchMS) || !(launchMS > 0)) return;
		UInt32 refID = victim->refID;
		NiVector3 start = victim->position;
		if (ragdoll) {
			float force = launchMS * c.runOverForcePerMS;
			victim->baseProcess->PushActorAway(victim, start.x - forwardX * kReach,
				start.y - forwardY * kReach, start.z - kReach * kLift, force);
		} else if (UInt8* cc = GetCharCtrl(victim)) {
			//the channel starts the body at as many units a second as the displacement is long and fades that out over the time
			NiVector3 disp(forwardX * launchMS * 70.0f, forwardY * launchMS * 70.0f, 0);
			ThisCall<void>(kAddr_ControllerPush, cc, &disp, kShoveTime);
		} else
			return;
		Log("runover: %08X %s at %.1f m/s", refID, ragdoll ? "ragdolled" : "shoved", launchMS);
		if (s_watchCount < kWatchSlots) s_watch[s_watchCount++] = {refID, start, launchMS, 0, 0, false};
	}

	void Hit(Actor* victim, TESObjectREFR* vehicle, float launchMS, float forwardX,
		float forwardY, bool ragdoll, bool interact, const Config& c)
	{
		if (!victim || !victim->baseProcess) return;
		UInt32 refID = victim->refID;
		if (ragdoll) SpikeRam::Struck(vehicle, victim);
		HorseStrike::Facts facts;
		facts.horse = IsLivingMountActor(victim);
		if (facts.horse) {
			facts.riddenByPlayer = HorseFalls::Ridden(refID);
			facts.ride = VehicleBusy(refID);
			facts.tethered = HorseTethers::Contains(refID);
			facts.cared = HorsePettingActive(refID);
			facts.knock = ragdoll;
		}
		auto horse = HorseStrike::Decide(facts);
		if (horse == HorseStrike::kKnockDown && !HorseFalls::Holds(refID) && !HorseFalls::BeginCrash(victim))
			horse = HorseStrike::kOnFeet;
		if (horse == HorseStrike::kRiddenFall) {
			bool queued = HorseFalls::Strike(victim, {forwardX * launchMS, forwardY * launchMS, 0}, ragdoll);
			Log("runover: ridden horse %08X %s queued %u", refID, ragdoll ? "crash" : "stumble", queued ? 1u : 0u);
			if (!queued) Strike(victim, vehicle, launchMS, forwardX, forwardY, false, c);
			return;
		}
		//the interaction binds to a ragdoll, a body left on its feet takes the whole push
		unsigned interaction = HorseStrike::Interacts(horse, interact, ragdoll)
			? PedestrianImpact::Prepare(vehicle, victim)
			: 0;
		if (horse != HorseStrike::kNotHorse) Log("runover: horse %08X outcome %u interaction %u", refID, (unsigned)horse, interaction ? 1u : 0u);
		Strike(victim, vehicle, launchMS * (interaction ? kInteractionShare : 1.0f), forwardX, forwardY, ragdoll, c);
		if (!interaction || PedestrianImpact::Arm(interaction)) return;
		TESForm* form = LookupForm(refID);
		if (form != victim || victim->GetDead() || !victim->baseProcess) return;
		Log("runover: %08X interaction unbound, full push", refID);
		Strike(victim, vehicle, launchMS, forwardX, forwardY, ragdoll, c);
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		for (unsigned i = 0; i < s_watchCount;) {
			Watch& w = s_watch[i];
			w.elapsed += dt;
			w.frames++;
			TESForm* form = LookupForm(w.refID);
			TESObjectREFR* ref = form && form->IsActor() ? (TESObjectREFR*)form : nullptr;
			bool last = !ref || w.elapsed >= kWatchSeconds;
			if (ref && (last || (!w.early && w.frames >= kWatchFrames))) {
				float dx = ref->position.x - w.start.x, dy = ref->position.y - w.start.y,
					  dz = ref->position.z - w.start.z;
				Log("runover: %08X moved %.0f/%.0f/%.0f in %.3fs, %.1f m/s against %.1f asked", w.refID,
					dx, dy, dz, w.elapsed, std::sqrt(dx * dx + dy * dy + dz * dz) / 70.0f / w.elapsed, w.launch);
				w.early = true;
			}
			if (!last) {
				i++;
				continue;
			}
			s_watch[i] = s_watch[--s_watchCount];
		}
	}

	void Reset()
	{
		s_watchCount = 0;
	}
}
