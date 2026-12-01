#pragma once

class PlayerCharacter;
class Actor;
struct NiVector3;

namespace Drivables::HorseArrival {
	bool FindStand(PlayerCharacter* player, Actor* horse, NiVector3& point, float& heading, bool beside = false);
}
