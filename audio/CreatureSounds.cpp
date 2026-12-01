#include "internal/prefix.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "audio/CreatureSounds.h"
#include "audio/HorseHoofAudio.h"
#include "audio/LoopApi.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables
{
	static bool PlayCreatureSoundForm(TESObjectREFR* actor, TESSound* soundForm, bool spatial,
		bool report, HorseHoofTrace::Playback* trace)
	{
		if (trace) {
			*trace = HorseHoofTrace::Playback();
			trace->outcome = HorseHoofTrace::kInvalidActor;
		}
		if (!actor || !actor->baseForm
			|| actor->baseForm->typeID != kFormType_TESCreature) return false;
		if (!soundForm || soundForm->typeID != kFormType_TESSound) {
			if (trace) trace->outcome = HorseHoofTrace::kMissingSound;
			if (report) Log("horse sound: sound form missing on %08X", actor->refID);
			return false;
		}
		if (trace) trace->form = soundForm->refID;
		NiNode* node = actor->GetRefNiNode();
		if (spatial && !node) {
			if (trace) trace->outcome = HorseHoofTrace::kNoNode;
			if (report) Log("horse sound: form %08X has no node on %08X", soundForm->refID, actor->refID);
			return false;
		}
		if (trace && node) {
			NiVector3 delta = { node->WorldTranslate().x - actor->position.x,
				node->WorldTranslate().y - actor->position.y,
				node->WorldTranslate().z - actor->position.z };
			trace->nodeOffset = sqrtf(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
		}
		if (spatial && !CdeclCall<bool>(0x82ECA0, soundForm,
			node->WorldTranslate().x, node->WorldTranslate().y,
			node->WorldTranslate().z, 1.0f)) {
			if (trace) trace->outcome = HorseHoofTrace::kOutOfRange;
			if (report) Log("horse sound: form %08X out of range",
				soundForm->refID);
			return true;
		}
		SoundHandle handle;
		UInt32 flags = BSGameSound::kFlag_UnkBit8
			| (spatial ? BSGameSound::kFlag_3D : BSGameSound::kFlag_2D);
		if (!HorseHoofAudio::Initialize(actor->refID, soundForm, handle, flags))
			BSAudioManager::Get()->InitSoundForm(handle, soundForm->refID, flags);
		if (trace) trace->key = handle.soundKey;
		if (handle.soundKey == 0xFFFFFFFF) {
			if (trace) trace->outcome = HorseHoofTrace::kUnresolved;
			if (report) Log("horse sound: form %08X could not resolve",
				soundForm->refID);
			return false;
		}
		if (spatial) {
			handle.SetPos(node->WorldTranslate());
			handle.SetNiNode(node);
		}
		if (trace) {
			//the sdk play wrapper discards the native acceptance result.
			bool accepted = ((bool(__thiscall*)(SoundHandle*, bool))0xAD8830)(&handle, false);
			trace->outcome = accepted ? HorseHoofTrace::kQueued : HorseHoofTrace::kRejected;
		}
		else handle.Play();
		if (report) Log("horse sound: form %08X key %08X spatial %u",
			soundForm->refID, handle.soundKey, spatial ? 1u : 0u);
		return true;
	}

	bool PlayCreatureSound(TESObjectREFR* actor, UInt32 slot, bool spatial,
		bool report, HorseHoofTrace::Playback* trace)
	{
		if (trace) {
			*trace = HorseHoofTrace::Playback();
			trace->outcome = HorseHoofTrace::kInvalidActor;
		}
		if (!actor || !actor->baseForm
			|| actor->baseForm->typeID != kFormType_TESCreature) return false;
		TESSound* soundForm = ThisCall<TESSound*>(0x5F92D0, actor->baseForm, slot); //no xnvse wrapper
		if (!soundForm) {
			if (trace) trace->outcome = HorseHoofTrace::kMissingSlot;
			if (report) Log("horse sound: slot %u missing on %08X", slot, actor->refID);
			return false;
		}
		return PlayCreatureSoundForm(actor, soundForm, spatial, report, trace);
	}

	static TESSound* s_horseHoofSound = nullptr;

	void BindHorseHoofSound(UInt8 modIndex)
	{
		constexpr UInt32 kHorseHoofSoundLocalID = 0xC33;
		TESForm* form = modIndex == 0xFF ? nullptr
			: LookupForm((UInt32(modIndex) << 24) | kHorseHoofSoundLocalID);
		s_horseHoofSound = form && form->typeID == kFormType_TESSound
			? static_cast<TESSound*>(form) : nullptr;
		HorseHoofAudio::Bind(s_horseHoofSound);
		Log("hoof sound: DrvHorseFootstep form %08X%s",
			s_horseHoofSound ? s_horseHoofSound->refID : 0,
			s_horseHoofSound ? " ready" : " unavailable");
	}

	void PlayHorseHoofSound(TESObjectREFR* actor, HorseHoofTrace::Playback& trace)
	{
		PlayCreatureSoundForm(actor, s_horseHoofSound, true, false, &trace);
	}
}
