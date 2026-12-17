#pragma once

class Actor;
class BSAnimGroupSequence;
class NiControllerSequence;

namespace HorseAnimClock
{
	void InitHooks();
	unsigned LoopCorrections();
	void DriveLoop(const NiControllerSequence* sequence);
	bool RiderLoopReady();
	float SourcePhaseOffset(Actor* actor);
	void SeedPhase(NiControllerSequence* sequence, float target, float clock);
	void SeedJump(BSAnimGroupSequence* sequence, float target, float clock);
	float JumpFlightRate(BSAnimGroupSequence* horse, BSAnimGroupSequence* rider, float airborneSeconds);
	bool BlendPhase(BSAnimGroupSequence* sequence, float target);
	bool CarryPhase(BSAnimGroupSequence* sequence, float target);
}
