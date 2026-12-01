#pragma once

namespace Drivables
{
	constexpr UInt32 kAddr_AnimDataPlayGroup = 0x494740;		//thiscall(animData, fullID, 1, -1, -1)
	constexpr UInt32 kAddr_GetGroupIDVariant = 0x897910;		//thiscall(actor, groupID, 0, 0, animData)
	//a sequence's stride time accumulates per update at the current frequency (a
	//frequency change never moves it), so a frequency write is phase
	//safe on its own. only the first update seeds it from (clock + offset) * frequency
	inline void SetSequenceFrequency(BSAnimGroupSequence* sequence, float frequency)
	{
		if (sequence && frequency > 0.001f) sequence->frequency = frequency;
	}

	constexpr UInt32 kAddr_QueueAnimAction = 0x8A73E0;			//thiscall(actor, 0xE, animData+0xE4)
	//only a high process stores an action: jip's hook at 0x8A7551 writes +0x2EC and +0x2F0 on any process, past the end of a 0x25C middle-high one
	void QueueAnimAction(Actor* actor, int action, BSAnimGroupSequence* sequence);
	UInt8* GetCharCtrl(Actor* actor);
	void ResetFallTime(Actor* actor);
	void ResetFallTime(Actor* actor, UInt8* rawCtrl);
}
