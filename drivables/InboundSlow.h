#pragma once

namespace Drivables::InboundSlow
{
	//slows game time for a moment when a guided missile first locks on the player, one
	//window per engagement, real-time length, so there is a chance to reach the flares
	//inbound is the warning state this frame, flared is a flare pop this frame
	void Update(bool inbound, bool flared);
	//a guided missile is about to be fired at the player, flightSeconds of game time away:
	//the clock is set so that flight fills the window, called before the projectile exists
	void Launch(float flightSeconds);
	void Reset();
	bool Active();
}
