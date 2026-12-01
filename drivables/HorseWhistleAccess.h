#pragma once

namespace Drivables
{
	bool HorseWhistleDriving();
	bool HorseWhistleMounting();
	bool HorseWhistleRidden(UInt32 id);
	void HorseWhistleViewForward(PlayerCharacter* player, float& x, float& y);
	void PlayHorseWhistleSound();
	bool LivingMountHostile(Actor* mount);
	bool ActorInWater(Actor* actor);
	bool TryHorseCareKey();
	void SuspendHorseFollowForWhistle(UInt32 refID);
	void ReleaseHorseWaitForInteraction(UInt32 refID);
}
