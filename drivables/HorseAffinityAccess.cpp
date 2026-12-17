#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "../dynamics/TumbleCore.h"
#include "../dynamics/SkidMarks.h"
#include "CoreState.h"
#include "HorseAffinity.h"
#include "HorseOwnership.h"
#include "HorseAppearance.h"
#include "HorseMount.h"
#include "HorseGaitPolicy.h"
#include "VehicleProfiles.h"
#include "MountAbility.h"

namespace Drivables::HorseAffinity
{
	Scene ReadCareScene(unsigned id)
	{
		auto* form = LookupForm(id);
		auto* player = PlayerCharacter::GetSingleton();
		if (!form || !form->IsActor() || !player || player->GetDead()) return {};
		auto* horse = static_cast<Actor*>(form);
		const Config* profile = ProfileForVehicle(horse);
		if (horse->IsDeleted() || horse->GetDisabled() || horse->GetDead() || !profile
			|| !MountAbility::Bond(*profile)) return {};
		auto* horseRoot = horse->GetRefNiNode();
		auto* playerRoot = player->GetRefNiNode();
		if (!horseRoot || !playerRoot) return {};
		return { reinterpret_cast<std::uintptr_t>(horse), reinterpret_cast<std::uintptr_t>(horseRoot),
			reinterpret_cast<std::uintptr_t>(player), reinterpret_cast<std::uintptr_t>(playerRoot) };
	}
	HorseAffinityTravel::Sample ReadRide()
	{
		HorseAffinityTravel::Sample result;
		const auto& ride = s_playerSession;
		auto* player = PlayerCharacter::GetSingleton();
		if (!ride.driving || !ride.driveActive || !ride.cfg.livingMount || ride.transition.phase
			|| !player || player->GetDead() || !player->GetRefNiNode()
			|| !HorseOwnership::IsStabled(ride.vehRefID)) return result;
		auto* form = LookupForm(ride.vehRefID);
		if (!form || !form->IsActor()) return result;
		auto* horse = static_cast<Actor*>(form);
		if (horse->IsDeleted() || horse->GetDisabled() || horse->GetDead()
			|| !horse->baseForm || !HorseAppearance::IsBase(horse->baseForm->refID)) return result;
		auto* root = horse->GetRefNiNode();
		auto* controller = reinterpret_cast<bhkCharacterController*>(GetCharCtrl(horse));
		float caps[HorseGaitPolicy::kRungs];
		HorseGaitPolicy::Caps(ride.cfg, caps);
		result.horse = ride.vehRefID;
		result.cell = horse->parentCell ? horse->parentCell->refID : 0;
		result.root = reinterpret_cast<std::uintptr_t>(root);
		result.x = horse->position.x; result.y = horse->position.y;
		result.speed = ride.planarMotion.speed;
		result.walkCap = caps[0];
		//matches mountmotion's player speed ceiling; rider injuries can only reduce it.
		result.topSpeed = (std::max)(ride.cfg.reverseMax,
			ride.cfg.topSpeed * HorseExperiencePolicy::Speed(HorseOwnership::Experience(ride.vehRefID)));
		result.intent = ride.actions.throttle > .05f || ride.actions.reverse > .05f;
		//0xca9600 reads context +0x10; the shared havok layout owns the offset assertion.
		result.safe = root && controller && HorseMount::Active()
			&& !HorseMount::JumpActionActive() && !HorseMount::DismountClipActive()
			&& controller->chrContext.hkState == hkpCharacterState::kState_OnGround
			&& !horse->inWater && !horse->isSwimming && !ride.mountSwimming.livingMountSwimming
			&& !ride.livingMountFallPresentation.falling && ride.mountTemperament.seconds <= 0
			&& (!ride.cfg.mountStamina || !ride.livingMountStamina.exhausted);
		return result;
	}
}
