#pragma once

class TESObjectREFR;
class Projectile;

namespace Drivables::TankFlameStream
{
	void InitHooks();
	bool Ready();
	bool CanFire();
	bool BeginLaunch(TESObjectREFR* hull, UInt32 attackerID);
	void EndLaunch();
	bool Own(Projectile* projectile, UInt32 hullID, UInt32 attackerID);
	bool IsSource(UInt32 hullID, Projectile* projectile);
	//world teardown only; stopped bursts retain attribution until native expiry
	void Reset();
}
