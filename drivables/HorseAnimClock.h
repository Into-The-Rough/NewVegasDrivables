#pragma once

class Actor;
class BSAnimGroupSequence;
class NiControllerSequence;

namespace HorseAnimClock
{
	void InitHooks();
	unsigned LoopCorrections();
	bool RiderLoopReady();
	float SourcePhaseOffset(Actor* actor);
	void SeedPhase(NiControllerSequence* sequence, float target, float clock);
	bool BlendPhase(BSAnimGroupSequence* sequence, float target);
	bool CarryPhase(BSAnimGroupSequence* sequence, float target);
}
