#pragma once

namespace Drivables
{
	//shadow diagnostics for the canonical parked pose design, computes the candidate
	//at a transition and logs one comparison line, never mutates anything
	void PoseShadowRecord(Actor* veh, const char* source);
}
