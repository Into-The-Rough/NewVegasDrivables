#pragma once

class Actor;

namespace Drivables::HorseGateTransitAccess
{
	void SyncHome(Actor* horse);
	bool RiderGrounded();
	void Strand();
	bool Reseat(Actor* horse);
}
