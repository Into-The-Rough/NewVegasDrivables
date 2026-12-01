#include "drivables/ArmSequenceTrace.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/Log.h"
#include <cstring>

namespace Drivables::ArmSequenceTrace {
#if DRIVABLES_BUILD_MODE == 0
	constexpr UInt32 kSequenceLimit = 64, kBlockLimit = 256;
	static const char* const kArmWords[] = {"Clavicle", "UpperArm", "Forearm", "Hand", "Weapon"};

	static bool ArmBone(const char* name)
	{
		if (!name) return false;
		for (const char* word : kArmWords)
			if (strstr(name, word)) return true;
		return false;
	}

	void Log(Actor* actor, const char* when)
	{
		BaseProcess* process = actor ? actor->baseProcess : nullptr;
		AnimData* animData = process ? process->GetAnimData() : nullptr;
		NiControllerManager* manager = animData ? animData->controllerMngr : nullptr;
		if (!manager) return;
		const char* id = actor->baseForm ? actor->baseForm->GetEditorID() : nullptr;
		::Log("arm sequences: %s %08X %s, weapon slot %04X up %04X down %04X, action %d, iron sights %u",
			id && *id ? id : "actor", actor->refID, when, animData->animGroupIDs[AnimData::kSequence_Weapon],
			animData->animGroupIDs[AnimData::kSequence_WeaponUp], animData->animGroupIDs[AnimData::kSequence_WeaponDown],
			process->GetCurrentAction(), process->GetIsAiming() ? 1 : 0);
		NiTArray<NiControllerSequence*>& sequences = manager->sequences;
		UInt32 count = sequences.firstFreeEntry < kSequenceLimit ? sequences.firstFreeEntry : kSequenceLimit;
		for (UInt32 i = 0; i < count; i++) {
			NiControllerSequence* seq = sequences.data[i];
			if (!seq || seq->state == NiControllerSequence::kState_Inactive || !seq->controlledBlocks || !seq->idTags
				|| seq->numControlledBlocks > kBlockLimit) continue;
			int priority = -1;
			UInt32 arms = 0;
			for (UInt32 b = 0; b < seq->numControlledBlocks; b++) {
				if (!ArmBone(seq->idTags[b].m_kAVObjectName.Get())) continue;
				++arms;
				if (seq->controlledBlocks[b].priority > priority) priority = seq->controlledBlocks[b].priority;
			}
			if (!arms) continue;
			::Log("arm sequences:   %s, %u arm blocks at priority %d, state %u, weight %.2f, time %.2f of %.2f",
				seq->sequenceName ? seq->sequenceName : "unnamed", arms, priority, seq->state, seq->weight, seq->lastScaledTime,
				seq->endKeyTime);
		}
	}
#else
	void Log(Actor*, const char*) {}
#endif
}
