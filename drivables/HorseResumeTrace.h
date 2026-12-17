#pragma once

#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
struct AnimData;
class Actor;
class TESObjectREFR;
class NiNode;
class bhkCharacterController;

namespace HorseResumeTrace {
	bool Active(unsigned horse);
	void Begin(TESObjectREFR* horse, unsigned rider);
	void Update(TESObjectREFR* horse, float dt);
	void Controller(unsigned rider, const bhkCharacterController* cc);
	void Terrain(unsigned horse, NiNode* root, bool after);
	void Visual(TESObjectREFR* horse, Actor* rider, AnimData* mount, AnimData* body);
	void End(const char* reason);
}
#endif
