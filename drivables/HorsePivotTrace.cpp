#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "HorsePivotTrace.h"
#include "HorseAnimTrace.h"
#include "Log.h"

namespace HorsePivotTrace
{
	void CaptureHeadBlend(AnimData* data)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		auto* frame = HorseAnimTrace::Current();
		if (!frame || !data) return;
		auto& out = frame->headBlend;
		out = {};
		if (data->actor && data->actor->ragDollController) {
			auto* ragdoll = data->actor->ragDollController;
			out.lookValid = 1;
			out.lookAllowed = ragdoll->isLookIK;
			out.lookActive = ragdoll->byte0B3;
			out.lookEnding = ragdoll->byte0B2;
		}
		static NiFixedString head = NiFixedString::Intern("Bip01 Head");
		NiControllerSequence* sequences[] = {
			data->animSequence[AnimData::kSequence_Movement],
			data->idleAnim ? data->idleAnim->agSequence : nullptr,
			data->animSeq100, data->animSequence[0]
		};
		NiInterpolator* owners[4] = {};
		NiBlendInterpolator* blend = nullptr;
		//bounded observation of native blend entries; no sdk accessor exposes this snapshot.
		for (unsigned slot = 0; slot < 4; ++slot) {
			auto* seq = sequences[slot];
			if (!seq || seq->manager != data->controllerMngr || !seq->controlledBlocks
				|| !seq->idTags || seq->numControlledBlocks > 128) continue;
			for (unsigned i = 0; i < seq->numControlledBlocks; ++i) {
				if (seq->idTags[i].m_kAVObjectName.Get() != head.Get()) continue;
				const auto& block = seq->controlledBlocks[i];
				owners[slot] = block.interpolator;
				if (!blend && seq->state != NiControllerSequence::kState_Inactive)
					blend = block.blendInterpolator;
				break;
			}
		}
		if (!blend) return;
		out.token = reinterpret_cast<std::uintptr_t>(blend);
		out.flags = blend->flags;
		out.count = blend->interpCount;
		out.high = blend->highPriority;
		out.next = blend->nextHighPriority;
		out.threshold = blend->weightThreshold;
		if (!blend->interpArray || blend->arraySize > 32) return;
		//0xa36bd0/0xa37260 consume 0x18-byte entries; retain values, never live pointers.
		for (unsigned i = 0; i < blend->arraySize && out.captured < HorseAnimTrace::kHeadContributors; ++i) {
			const auto& item = blend->interpArray[i];
			if (!item.interpolator) continue;
			auto& copy = out.items[out.captured++];
			copy.token = reinterpret_cast<std::uintptr_t>(item.interpolator);
			copy.slot = i;
			for (unsigned slot = 0; slot < 4; ++slot)
				if (owners[slot] == item.interpolator) copy.owners |= 1u << slot;
			copy.priority = item.priority;
			copy.weight = item.weight;
			copy.normalized = item.normalizedWeight;
			copy.ease = item.easeSpinner;
			copy.time = item.updateTime;
		}
	}

	void CaptureNeck(NiNode* root, bool lifeWaiting)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		auto* frame = HorseAnimTrace::Current();
		if (!frame || !root) return;
		frame->lifeWaiting = lifeWaiting;
		static NiFixedString names[] = {
			NiFixedString::Intern("Bip01 Neck"), NiFixedString::Intern("Bip01 Neck1"),
			NiFixedString::Intern("Bip01 Neck2"), NiFixedString::Intern("Bip01 Head")
		};
		static_assert(sizeof(names) / sizeof(*names) == HorseAnimTrace::kNeckNodes);
		for (unsigned i = 0; i < HorseAnimTrace::kNeckNodes; ++i) {
			auto* node = root->GetObjectByName(&names[i]);
			frame->neckToken[i] = reinterpret_cast<std::uintptr_t>(node);
			if (!node) continue;
			for (unsigned row = 0; row < 3; ++row)
				for (unsigned col = 0; col < 3; ++col)
					frame->neckRotation[i][row * 3 + col] = node->m_transformLocal.rotate.cr[row][col];
		}
	}

	Snapshot Capture(AnimData* data, TESIdleForm* expected, bool playing)
	{
		Snapshot out;
		out.data = reinterpret_cast<std::uintptr_t>(data);
		out.expected = expected ? expected->refID : 0;
		out.playing = playing;
		if (!data) return out;
		out.clock = data->timePassed;
		AnimIdle* idle = data->idleAnim;
		AnimIdle* queued = data->queuedIdleAnim;
		out.queued = queued && queued->idleForm ? queued->idleForm->refID : 0;
		out.idle = reinterpret_cast<std::uintptr_t>(idle);
		if (!idle) return out;
		//0x496fe0/0x497040 own idle state and sequence; 0x55b980 reads its form.
		out.idleState = idle->unk08;
		out.form = idle->idleForm ? idle->idleForm->refID : 0;
		NiControllerSequence* sequence = idle->agSequence;
		out.sequence = reinterpret_cast<std::uintptr_t>(sequence);
		if (!sequence) return out;
		//0xa34540 labels these fields; snapshots retain values, never engine objects.
		out.sequenceState = sequence->state;
		out.cycle = sequence->cycleType;
		out.sample = sequence->lastScaledTime;
		out.begin = sequence->beginKeyTime;
		out.end = sequence->endKeyTime;
		out.frequency = sequence->frequency;
		out.blendEnd = sequence->endTime;
		return out;
	}

	static void Dump(const char* when, const char* side, const Snapshot& s)
	{
		Log("horse pivot trace: %s %s playing %u data %llX clock %.6f idle %llX/%u expected %08X form %08X queued %08X seq %llX/%u cycle %u sample %.6f range %.6f/%.6f freq %.6f blend-end %.6f",
			when, side, unsigned(s.playing), static_cast<unsigned long long>(s.data), s.clock,
			static_cast<unsigned long long>(s.idle), s.idleState, s.expected, s.form, s.queued,
			static_cast<unsigned long long>(s.sequence), s.sequenceState, s.cycle,
			s.sample, s.begin, s.end, s.frequency, s.blendEnd);
	}

	void Observe(State& state, const Frame& frame, bool started)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (state.reported) return;
		if (started && (!frame.horse.playing || !frame.rider.playing)) {
			state.reported = true;
			Log("horse pivot trace: dropout at %.6fs rate %.6f lost %s previous %u elapsed %.6f rate %.6f",
				frame.elapsed, frame.rate, !frame.horse.playing
					? (!frame.rider.playing ? "both" : "horse") : "rider",
				unsigned(state.sampled), state.previous.elapsed, state.previous.rate);
			if (state.sampled) {
				Dump("before", "horse", state.previous.horse);
				Dump("before", "rider", state.previous.rider);
			}
			Dump("dropout", "horse", frame.horse);
			Dump("dropout", "rider", frame.rider);
		}
		state.previous = frame;
		state.sampled = true;
	}
}
