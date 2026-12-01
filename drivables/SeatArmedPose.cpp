#include "drivables/SeatArmedPose.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "drivables/HorseAnimClock.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::SeatArmedPose {
	constexpr uint32_t kClipCapacity = 32;
	//the seat part keys these, the arms part every other bone of its seat clip but the engine's own nodes
	static const char* const kBones[] = {"Bip01 NonAccum", "Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
		"Bip01 Neck", "Bip01 Neck1", "Bip01 Head", "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 L Toe0",
		"Bip01 R Thigh", "Bip01 R Calf", "Bip01 R Foot", "Bip01 R Toe0"};
	static const char* const kEngineNodes[] = {"Bip01", "Weapon", "HeadAnims", "Camera1st", "Camera3rd"};
	constexpr uint32_t kBoneCount = sizeof(kBones) / sizeof(kBones[0]);
	constexpr uint32_t kArmsBlockLimit = 64;

	struct Clip {
		char stem[64] = "";
		Part part = Part::Seat;
		bool tried = false;
		KFModel* model = nullptr;
		NiFixedString name;
		char path[192] = "";
	};

	static Clip s_clips[kClipCapacity];

	//the seat clip's file name without its folder or extension
	static bool StemOf(uint32_t idleFormID, char (&stem)[64])
	{
		TESForm* form = idleFormID ? LookupForm(idleFormID) : nullptr;
		if (!form || form->typeID != kFormType_TESIdleForm) return false;
		const char* path = ((TESIdleForm*)form)->anim.GetModelPath();
		if (!path || !*path) return false;
		const char* name = path;
		for (const char* at = path; *at; at++)
			if (*at == '\\' || *at == '/') name = at + 1;
		const char* dot = strrchr(name, '.');
		size_t length = dot ? size_t(dot - name) : strlen(name);
		if (!length || length >= sizeof(stem) || !dot || _stricmp(dot, ".kf")) return false;
		memcpy(stem, name, length);
		stem[length] = 0;
		return true;
	}

	template<size_t N>
	static bool Listed(const char* bone, const char* const (&list)[N])
	{
		for (const char* entry : list)
			if (bone && !strcmp(bone, entry)) return true;
		return false;
	}

	static bool Allowed(const char* bone, Part part)
	{
		if (part != Part::Arms) return Listed(bone, kBones);
		return bone && !Listed(bone, kBones) && !Listed(bone, kEngineNodes);
	}

	static bool Load(Clip& clip)
	{
		if (clip.tried) return clip.model != nullptr;
		clip.tried = true;
		char name[96];
		sprintf_s(clip.path, "Meshes\\Characters\\_male\\IdleAnims\\Drivables\\seat_armed\\%s_%s.kf", clip.stem,
			Name(clip.part));
		sprintf_s(name, "DrvSeatArmed_%s_%s", clip.stem, Name(clip.part));
		clip.name = NiFixedString::Intern(name);
		ModelLoader* loader = ModelLoader::GetSingleton();
		KFModel* model = loader ? loader->LoadKFModel(clip.path) : nullptr;
		NiControllerSequence* seq = model ? model->controllerSequence : nullptr;
		if (!seq) return false;
		uint32_t limit = clip.part == Part::Arms ? kArmsBlockLimit : kBoneCount;
		bool valid = !seq->manager && !seq->partnerSequence && !seq->unk6C && !seq->word70
			&& seq->state == NiControllerSequence::kState_Inactive && seq->numControlledBlocks
			&& seq->numControlledBlocks <= limit && seq->controlledBlocks && seq->idTags
			&& seq->cycleType == NiControllerSequence::kCycle_Loop && seq->beginKeyTime == 0 && seq->frequency == 1
			&& seq->endKeyTime > 0 && (!seq->textKeyData || !seq->textKeyData->m_uiNumKeys);
		for (uint32_t i = 0; valid && i < seq->numControlledBlocks; i++) {
			const char* type = seq->idTags[i].m_kCtlrType.Get();
			valid = Allowed(seq->idTags[i].m_kAVObjectName.Get(), clip.part) && !strcmp(type, "NiTransformController")
				&& seq->controlledBlocks[i].priority == kSeatPriority;
		}
		if (valid) clip.model = model;
		else Log("seat armed clip: rejected %s, not built by tools/build_seat_armed_clips.py", clip.path);
		return valid;
	}

	static int32_t Find(const char* stem, Part part)
	{
		for (uint32_t i = 0; i < kClipCapacity; i++) {
			if (!s_clips[i].stem[0]) {
				strcpy_s(s_clips[i].stem, stem);
				s_clips[i].part = part;
				return int32_t(i);
			}
			if (s_clips[i].part == part && !_stricmp(s_clips[i].stem, stem)) return int32_t(i);
		}
		return -1;
	}

	static AnimData* DataOf(Actor* actor)
	{
		AnimData* data = actor && actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		return data && data->actor == actor && data->nSceneRoot && data->controllerMngr ? data : nullptr;
	}

	static bool Current(const Layer& layer, Actor* actor)
	{
		AnimData* data = DataOf(actor);
		return data && actor == layer.actor && data == layer.data && data->nSceneRoot == layer.root
			&& data->controllerMngr == layer.manager;
	}

	static NiControllerSequence* Sequence(const Layer& layer)
	{
		if (layer.clip < 0 || !layer.manager) return nullptr;
		NiControllerSequence* seq = layer.manager->GetSequenceByName(s_clips[layer.clip].name);
		return seq && seq->manager == layer.manager ? seq : nullptr;
	}

	static void Forget(Layer& layer)
	{
		bool noPair = layer.noPair;
		layer = Layer();
		layer.noPair = noPair;
	}

	//every part shares its seat clip's keys and length, so one clock serves them all
	static void Follow(NiControllerSequence* seq, NiControllerSequence* clock, AnimData* data)
	{
		if (!clock || clock == seq || clock->state == NiControllerSequence::kState_Inactive
			|| !std::isfinite(clock->lastScaledTime) || std::fabs(clock->endKeyTime - seq->endKeyTime) > 0.001f
			|| clock->frequency != seq->frequency || std::fabs(clock->lastScaledTime - seq->lastScaledTime) <= kPhaseSlack)
			return;
		HorseAnimClock::SeedPhase(seq, clock->lastScaledTime, data->timePassed);
	}

	NiControllerSequence* Playing(const Layer& layer, Actor* actor)
	{
		if (!layer.laid || layer.fading || !Current(layer, actor)) return nullptr;
		NiControllerSequence* seq = Sequence(layer);
		return seq && seq->state != NiControllerSequence::kState_Inactive ? seq : nullptr;
	}

	Change Update(Layer& layer, Actor* actor, uint32_t idleFormID, Part part, bool want, float easeIn, float easeOut,
		NiControllerSequence* seed, NiControllerSequence* follow, const char*& clip)
	{
		clip = layer.clip >= 0 ? s_clips[layer.clip].path : nullptr;
		if (!actor) return Change::None;
		//a rebuilt skeleton took the old manager and the clip on it
		if (layer.laid && !Current(layer, actor)) Forget(layer);
		NiControllerSequence* seq = layer.laid ? Sequence(layer) : nullptr;
		if (layer.laid && (!seq || seq->state == NiControllerSequence::kState_Inactive)) {
			Forget(layer);
			seq = nullptr;
		}
		if (!want) {
			if (!seq || layer.fading) return Change::None;
			TempNiRefObject lease(seq);
			seq->Deactivate(easeOut, false);
			layer.fading = true;
			return Change::Lifted;
		}
		if (seq) {
			if (!layer.fading) Follow(seq, follow, layer.data);
			return Change::None;
		}
		char stem[64];
		int32_t index = StemOf(idleFormID, stem) ? Find(stem, part) : -1;
		if (index < 0 || !Load(s_clips[index])) {
			if (layer.noPair) return Change::None;
			layer.noPair = true;
			clip = index >= 0 ? s_clips[index].path : nullptr;
			return Change::NoPair;
		}
		AnimData* data = DataOf(actor);
		if (!data) return Change::None;
		Layer next;
		next.actor = actor;
		next.data = data;
		next.root = data->nSceneRoot;
		next.manager = data->controllerMngr;
		next.clip = index;
		next.noPair = layer.noPair;
		TempNiRefObject root(next.root), manager(next.manager);
		seq = Sequence(next);
		if (!seq) {
			auto* clone = static_cast<NiControllerSequence*>(s_clips[index].model->controllerSequence->Clone());
			TempNiRefObject lease(clone);
			if (!clone || !next.manager->AddSequence(clone, s_clips[index].name, true) || !Current(next, actor)
				|| Sequence(next) != clone) return Change::None;
			seq = clone;
		}
		TempNiRefObject lease(seq);
		if (seq->state != NiControllerSequence::kState_Inactive) seq->Deactivate(0, false);
		if (!seq->Activate(kSeatPriority, true, 1, easeIn) || !Current(next, actor)) return Change::None;
		next.laid = true;
		layer = next;
		Follow(seq, seed, data);
		clip = s_clips[index].path;
		return Change::Laid;
	}

	void Drop(Layer& layer, Actor* actor, float ease)
	{
		if (layer.laid && Current(layer, actor))
			if (NiControllerSequence* seq = Sequence(layer)) {
				TempNiRefObject lease(seq);
				if (seq->state != NiControllerSequence::kState_Inactive) seq->Deactivate(ease, false);
			}
		Forget(layer);
	}
}
