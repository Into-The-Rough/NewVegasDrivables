#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "drivables/RideContinuation.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/GroundWatch.h"
#include "drivables/Hostility.h"
#include "drivables/VehicleCombat.h"
#include <cmath>

namespace Drivables::GroundWatch {
	static float s_wait = 0;
	constexpr float kDegrees = 57.29578f;

	void Reset() { s_wait = 0; }

	void Update(TESObjectREFR* ride, float dt)
	{
#if DRIVABLES_BUILD_MODE == 0
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		ProcessManager* manager = ProcessManager::Get();
		s_wait -= dt;
		if (s_wait > 0 || !ride || !player || !manager) return;
		s_wait = kReportSeconds;
		UInt32 ids[kReported];
		float ranges[kReported];
		UInt32 kept = 0, walked = 0, within = 0;
		for (auto node = manager->highActors.Head(); node && walked++ < kScanned; node = node->next) {
			Actor* actor = node->data;
			if (!actor || actor == player || actor->GetDead() || actor->GetDisabled() || !actor->GetRefNiNode() || actor->isTeammate
				|| IsRegisteredVehicleActor(actor) || IsCombatSurrogate(actor->refID))
				continue;
			float x = actor->position.x - ride->position.x, y = actor->position.y - ride->position.y, z = actor->position.z - ride->position.z;
			float range = x * x + y * y + z * z;
			if (range > kRange * kRange) continue;
			++within;
			UInt32 at = kept < kReported ? kept++ : kReported;
			while (at > 0 && range < ranges[at - 1]) {
				if (at < kReported) {
					ids[at] = ids[at - 1];
					ranges[at] = ranges[at - 1];
				}
				--at;
			}
			if (at < kReported) {
				ids[at] = actor->refID;
				ranges[at] = range;
			}
		}
		//the engine is asked about each, every actor is looked up again by its id after it
		UInt32 hostile = 0;
		for (UInt32 i = 0; i < kept; i++) {
			if (!Hostility::Attacks(ids[i], player->refID)) continue;
			TESForm* form = LookupForm(ids[i]);
			Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!actor || actor->GetDead() || !actor->baseProcess) continue;
			++hostile;
			ContChangesEntry* held = actor->baseProcess->GetWeaponInfo();
			TESObjectWEAP* gun = held && held->type && held->type->typeID == kFormType_TESObjectWEAP ? (TESObjectWEAP*)held->type : nullptr;
			Actor* target = actor->GetCombatTarget();
			const char* name = actor->baseForm ? actor->baseForm->GetName() : nullptr;
			//the ranged attack fires only with the shooter's own heading and pitch inside a cone of its aim point (0x9D1DE0,
			//half of the larger of the gun's aim arc and 15 degrees): how far off the player's capsule they stand
			float x = player->position.x - actor->position.x, y = player->position.y - actor->position.y, z = player->position.z - actor->position.z;
			float yawOff = std::remainder(std::atan2(x, y) - actor->rotation.z, 6.2831853f) * kDegrees;
			float pitchOff = (-std::atan2(z, std::sqrt(x * x + y * y)) - actor->rotation.x) * kDegrees;
			//0x8A8230 = Actor::GetDetectionValue, above 0 the other is detected, -100 with no detection data
			Log("ground watch: %08X %s %.0f away, %.0f below, detection of the player %d, in combat %u, target %08X, gun %08X out %u, "
				"best range %.0f, furthest %.0f, off the player by yaw %.0f pitch %.0f, own pitch %.0f",
				ids[i], name ? name : "", std::sqrt(ranges[i]), ride->position.z - actor->position.z, ThisCall<SInt32>(0x8A8230, actor, player),
				actor->IsInCombat(false) ? 1u : 0u, target ? target->refID : 0, gun ? gun->refID : 0,
				actor->baseProcess->IsWeaponOut() ? 1u : 0u, gun ? gun->maxRange : 0.0f, gun ? gun->maxRange * 4.0f : 0.0f, yawOff, pitchOff,
				actor->rotation.x * kDegrees);
		}
		Log("ground watch: %u actors within %.0f of %08X, %u of the nearest %u hostile to the player", within, kRange, ride->refID, hostile, kept);
#endif
	}
}
