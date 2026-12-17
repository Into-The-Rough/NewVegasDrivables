#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "HorsePivotNative.h"
#include "RideContinuation.h"
#include <cfloat>
#include <cmath>

namespace HorsePivotNative
{
	static bool s_stopping = false;
	struct StopScope
	{
		StopScope() { s_stopping = true; }
		~StopScope() { s_stopping = false; }
	};

	bool Active(AnimData* data, bool rider)
	{
		if (!data || !data->controllerMngr) return false;
		static const NiFixedString names[2][2] = {
			{ NiFixedString::Intern("Meshes\\Drivables\\HAP_Horse\\actions\\turn_left.kf"),
			  NiFixedString::Intern("Meshes\\Drivables\\HAP_Horse\\actions\\turn_right.kf") },
			{ NiFixedString::Intern("Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_TurnLeft.kf"),
			  NiFixedString::Intern("Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_TurnRight.kf") }
		};
		for (const auto& name : names[rider ? 1 : 0]) {
			auto* sequence = data->controllerMngr->GetSequenceByName(name);
			if (sequence && sequence->manager == data->controllerMngr
				&& sequence->state != NiControllerSequence::kState_Inactive) return true;
		}
		return false;
	}

	bool Ready(AnimData* data)
	{
		if (!data || !data->controllerMngr) return false;
		//0x496080 retains the departing movement at +100 until its native fade ends
		const NiControllerSequence* movement[] = {data->animSequence[AnimData::kSequence_Movement], data->animSeq100};
		for (auto* sequence : movement)
			if (sequence && (sequence->manager != data->controllerMngr || sequence->state != NiControllerSequence::kState_Inactive)) return false;
		return true;
	}

	static bool PublishedLevel(NiControllerSequence* sequence, float& level)
	{
		if (sequence->state == NiControllerSequence::kState_Inactive) { level = 0; return true; }
		if (sequence->lastTime == -FLT_MAX) { level = 0; return true; }
		if (!sequence->controlledBlocks || !sequence->idTags || sequence->numControlledBlocks > 128
			|| !std::isfinite(sequence->weight) || sequence->weight <= 0) return false;
		static NiFixedString head = NiFixedString::Intern("Bip01 Head");
		//knvse getEaseSpinner pattern; the sdk has no published-ease getter.
		for (unsigned i = 0; i < sequence->numControlledBlocks; ++i) {
			if (sequence->idTags[i].m_kAVObjectName.Get() != head.Get()) continue;
			const auto& block = sequence->controlledBlocks[i];
			auto* blend = block.blendInterpolator;
			if (!blend || !blend->interpArray || blend->interpCount <= 1
				|| block.blendIdx >= blend->arraySize) return false;
			const auto& item = blend->interpArray[block.blendIdx];
			if (item.interpolator != block.interpolator) return false;
			//0xa32290 publishes weight*transition and ease separately.
			level = item.weight / sequence->weight * item.easeSpinner;
			return std::isfinite(level) && level >= 0 && level <= 1;
		}
		return false;
	}

	bool Stop(AnimData* data, TESIdleForm* form, TESIdleForm* returnTo)
	{
		if (!data || !form) return true;
		if (s_stopping || !data->actor || data->byte0CD || !data->nSceneRoot || !data->controllerMngr) return false;
		StopScope scope;
		auto token = Drivables::RideContinuation::Capture(data->actor, data);
		auto* root = data->nSceneRoot;
		auto* manager = data->controllerMngr;
		auto current = [&]() {
			return Drivables::RideContinuation::Current(token)
				&& !data->byte0CD && data->nSceneRoot == root && data->controllerMngr == manager;
		};
		TempNiRefObject rootLease(root), managerLease(manager);
		auto seat = [&]() {
			if (returnTo && root && manager && !data->idleAnim && !data->queuedIdleAnim) {
				//request while the outgoing pose is still published; native startgroup blends from it.
				data->PlayIdle(returnTo);
				return current();
			}
			return true;
		};
		auto* sequence = data->idleAnim && data->idleAnim->idleForm == form
			? data->idleAnim->agSequence : nullptr;
		TempNiRefObject sequenceLease(sequence);
		NiFixedString name = NiFixedString::Intern(sequence && sequence->sequenceName ? sequence->sequenceName : "");
		if (data->queuedIdleAnim && data->queuedIdleAnim->idleForm == form) {
			//0x498670 frees this idle slot; unlike stopidle it preserves a foreign current idle.
			ThisCall<int>(0x498670, data, &data->queuedIdleAnim);
			if (!current()) return false;
		}
		if (!data->idleAnim || data->idleAnim->idleForm != form || data->idleAnim->agSequence != sequence) return seat();
		if (!sequence && !data->idleAnim->unk08 && !data->idleAnim->unk10) {
			ThisCall<int>(0x498670, data, &data->idleAnim);
			return current() && seat();
		}
		if (!sequence || manager->GetSequenceByName(name) != sequence
			|| sequence->manager != manager) return true;
		float level = 1;
		bool entering = sequence->state == NiControllerSequence::kState_EaseIn
			|| sequence->state == NiControllerSequence::kState_TransDest;
		if (entering && !PublishedLevel(sequence, level)) return true;
		float clock = data->timePassed;
		if (!std::isfinite(clock)) return true;
		if (entering) {
			sequence->Deactivate(kReleaseSeconds, false);
			if (!current()) return false;
			if (manager->GetSequenceByName(name) != sequence || sequence->manager != manager) return true;
		}
		if (data->idleAnim && data->idleAnim->idleForm == form
			&& data->idleAnim->agSequence == sequence) {
			//preserve foreign queued requests as releasePatIdle does.
			if (data->queuedIdleAnim) ThisCall<void>(0x498910, data, false, false);
			else data->StopIdle();
			if (!current()) return false;
		}
		if (entering && manager->GetSequenceByName(name) == sequence
			&& sequence->manager == manager && sequence->state == NiControllerSequence::kState_EaseOut) {
			//knvse deactivateNoReset: reverse the native fade from its published level.
			sequence->startTime = clock - kReleaseSeconds * (1 - level);
			sequence->endTime = clock + kReleaseSeconds * level;
		}
		return seat();
	}
}
