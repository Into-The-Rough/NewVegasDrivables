#pragma once

class Actor;
class TESForm;

namespace Drivables::HorseFriendlyFire
{
	void InitHooks();
	bool PreserveWait(Actor* horse, TESForm* attacker);
}
