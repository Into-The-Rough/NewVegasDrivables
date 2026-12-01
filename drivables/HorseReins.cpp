#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "HorseReins.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "SessionLimits.h"
#include "Log.h"
#include <cstring>

namespace HorseReins
{
	constexpr float kEase = 0.18f;
	struct Context
	{
		UInt32 id = 0;
		Actor* horse = nullptr;
		AnimData* animation = nullptr;
		NiNode* root = nullptr;
		NiControllerManager* manager = nullptr;
	};
	struct State
	{
		Context context;
		unsigned epoch = 0;
		bool busy = false, cancel = false, shown = false;
		bool wasHidden[2] = {};
	};
	static State s_states[Drivables::kMaxAiSessions + 1];
	static KFModel* s_model = nullptr;
	static bool s_attempted = false;

	static NiFixedString& SequenceName()
	{
		static NiFixedString name = NiFixedString::Intern("DrvHorseReins_Stowed");
		return name;
	}

	static bool Current(const Context& context)
	{
		TESForm* form = context.id ? Drivables::LookupForm(context.id) : nullptr;
		if (!form || form != context.horse || !form->IsActor()) return false;
		Actor* horse = (Actor*)form;
		AnimData* data = horse->baseProcess ? horse->baseProcess->GetAnimData() : nullptr;
		return data && data == context.animation && data->actor == horse
			&& data->nSceneRoot == context.root && data->controllerMngr == context.manager;
	}

	static NiControllerSequence* Sequence(const Context& context)
	{
		if (!Current(context)) return nullptr;
		NiControllerSequence* sequence = context.manager->GetSequenceByName(SequenceName());
		return sequence && sequence->manager == context.manager ? sequence : nullptr;
	}

	static bool Show(State& state, bool show)
	{
		if (state.shown == show) return true;
		Context context = state.context;
		if (!Current(context)) return false;
		TempNiRefObject root(context.root);
		static NiFixedString names[2] = {
			NiFixedString::Intern("Mounted Reins L"), NiFixedString::Intern("Mounted Reins R")
		};
		NiAVObject* shapes[2] = {
			context.root->GetObjectByName(&names[0]), context.root->GetObjectByName(&names[1])
		};
		if (!shapes[0] || !shapes[1] || !shapes[0]->GetTriShape() || !shapes[1]->GetTriShape()) return false;
		for (unsigned i = 0; i < 2; ++i) {
			if (show) state.wasHidden[i] = (shapes[i]->m_flags & NiAVObject::kNiFlag_Hidden) != 0;
			shapes[i]->SetHidden(show ? false : state.wasHidden[i]);
		}
		state.shown = show;
		return true;
	}

	static void Stop(State& state)
	{
		Context context = state.context;
		Show(state, false);
		if (NiControllerSequence* sequence = Sequence(context)) {
			TempNiRefObject root(context.root), manager(context.manager), lease(sequence);
			if (sequence->state != NiControllerSequence::kState_Inactive)
				sequence->Deactivate(0, false);
		}
	}

	struct Operation
	{
		State& state;
		Operation(State& value) : state(value) { state.busy = true; }
		~Operation()
		{
			if (state.cancel) {
				state.cancel = false;
				Stop(state);
				state.context = {};
				state.shown = state.cancel = false;
			}
			state.busy = false;
		}
	};

	static bool Available()
	{
		if (s_attempted) return s_model != nullptr;
		s_attempted = true;
		ModelLoader* loader = ModelLoader::GetSingleton();
		KFModel* model = loader ? loader->LoadKFModel("Meshes\\drivables\\hap_horse\\reins_stowed.kf") : nullptr;
		NiControllerSequence* sequence = model ? model->controllerSequence : nullptr;
		if (!sequence || sequence->manager || sequence->partnerSequence || sequence->unk6C || sequence->word70
			|| sequence->state != NiControllerSequence::kState_Inactive || sequence->numControlledBlocks != 4
			|| sequence->cycleType != NiControllerSequence::kCycle_Loop || sequence->beginKeyTime != 0
			|| sequence->endKeyTime != 1 || sequence->frequency != 1 || !sequence->controlledBlocks || !sequence->idTags) {
			Log("horse reins: stowed source unavailable");
			return false;
		}
		static const char* const bones[4] = {
			"DrvHorseReinGripL", "DrvHorseReinGripR", "DrvHorseReinGuideL", "DrvHorseReinGuideR"
		};
		unsigned found = 0;
		for (unsigned i = 0; i < 4; ++i) {
			const char* name = sequence->idTags[i].m_kAVObjectName.Get();
			const char* type = sequence->idTags[i].m_kCtlrType.Get();
			if (!name || !type || std::strcmp(type, "NiTransformController")
				|| sequence->controlledBlocks[i].priority != 100) return false;
			for (unsigned j = 0; j < 4; ++j)
				if (!std::strcmp(name, bones[j])) found |= 1u << j;
		}
		if (found != 15) return false;
		s_model = model;
		SequenceName();
		return true;
	}

	void Clear(unsigned slot)
	{
		if (slot >= Drivables::kMaxAiSessions + 1) return;
		State& state = s_states[slot];
		++state.epoch;
		state.cancel = true;
		if (state.busy) return;
		Operation operation(state);
	}

	void Update(unsigned slot, const Frame& frame)
	{
		if (slot >= Drivables::kMaxAiSessions + 1) return;
		State& state = s_states[slot];
		if (state.busy) return;
		Operation operation(state);
		if (!frame.enabled || !frame.visible || !frame.horse || !frame.horseAnimation) {
			state.cancel = true;
			return;
		}
		const unsigned epoch = state.epoch;
		AnimData* data = frame.horseAnimation;
		Context context = { frame.horse->refID, frame.horse, data, data->nSceneRoot, data->controllerMngr };
		auto horseToken = Drivables::RideContinuation::Capture(frame.horse, data);
		auto riderToken = Drivables::RideContinuation::Capture(frame.rider, frame.riderAnimation);
		auto valid = [&]() {
			return state.epoch == epoch && !state.cancel && Current(context)
				&& Drivables::RideContinuation::Current(horseToken)
				&& Drivables::RideContinuation::Current(riderToken);
		};
		if (!valid() || !context.root || !context.manager) { state.cancel = true; return; }
		const Context& old = state.context;
		if (old.id != context.id || old.horse != context.horse || old.animation != context.animation
			|| old.root != context.root || old.manager != context.manager) {
			Stop(state);
			if (!valid()) { state.cancel = true; return; }
			state.context = context;
			state.shown = false;
		}
		if (!Available() || !valid()) { state.cancel = true; return; }
		NiControllerSequence* sequence = Sequence(context);
		TempNiRefObject root(context.root), manager(context.manager);
		if (!sequence) {
			//native clone returns a base sequence; the manager owns it after add
			NiControllerSequence* clone = static_cast<NiControllerSequence*>(s_model->controllerSequence->Clone());
			if (!clone) { state.cancel = true; return; }
			TempNiRefObject lease(clone);
			if (!valid()) { state.cancel = true; return; }
			if (!context.manager->AddSequence(clone, SequenceName(), true) || !valid()) {
				state.cancel = true;
				return;
			}
			sequence = Sequence(context);
			if (sequence != clone) { state.cancel = true; return; }
		}
		TempNiRefObject lease(sequence);
		if (!frame.held && sequence->state == NiControllerSequence::kState_Inactive) {
			if (!sequence->Activate(100, true, 1, state.shown ? kEase : 0) || !valid()) {
				state.cancel = true;
				return;
			}
		}
		else if (frame.held && sequence->state != NiControllerSequence::kState_Inactive
			&& sequence->state != NiControllerSequence::kState_EaseOut) {
			sequence->Deactivate(kEase, false);
			if (!valid()) { state.cancel = true; return; }
		}
		if (!Show(state, true)) state.cancel = true;
	}
}
