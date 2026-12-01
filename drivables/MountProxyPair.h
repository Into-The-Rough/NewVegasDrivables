#pragma once

class Actor;
class TESObjectREFR;

namespace Drivables::MountProxyPair
{
	void InitHooks();
	bool Bind(Actor* rider, Actor* mount);
	bool BindVehicle(Actor* rider, TESObjectREFR* vehicle, unsigned hull);
	unsigned HorseForRider(unsigned rider);
	unsigned VehicleForRider(unsigned rider);
	bool OwnCollision(unsigned rider, unsigned ref);
	unsigned Partner(unsigned ref);
	bool Any();
	void Unbind(unsigned ref);
	void Reset();
	void Update();
}
