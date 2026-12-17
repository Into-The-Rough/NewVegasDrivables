#include "dynamics/VehiclePresentation.h"
#include "nvse/GameForms.h"
#include "RideControls.h"
#include "drivables/RideContinuation.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/CarAnim.h"
#include "drivables/IdleCleanup.h"
#include "drivables/IdleHandover.h"
#include "drivables/DoorAnimation.h"
#include "dynamics/RiderAlignment.h"
#include "drivables/Log.h"
#include "drivables/CarAnimAddonAssets.h"
#include "drivables/Config.h"
#include "drivables/VehicleProfiles.h"
#include <Windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables { bool KeyHeld(UInt32 scancode); }

namespace CarAnim
{
	using namespace CarAnimPolicy;

	struct Entry
	{
		UInt8 group;
		bool loop;
		float length;
		const char* path;
	};

	static const Entry kEntries[] = {
		{ kGIdle, true, 16.6667f, "SpecialIdle_DrvCar_Driver_Idle.kf" },
		{ kGSteerLStart, false, 0.6334f, "SpecialIdle_DrvCar_Steer_45_Left_Start.kf" },
		{ kGSteerLLoop, true, 0.3667f, "SpecialIdle_DrvCar_Steer_45_Left_Loop.kf" },
		{ kGSteerLEnd, false, 0.6000f, "SpecialIdle_DrvCar_Steer_45_Left_End.kf" },
		{ kGSteerRStart, false, 0.6334f, "SpecialIdle_DrvCar_Steer_45_Right_Start.kf" },
		{ kGSteerRLoop, true, 0.3667f, "SpecialIdle_DrvCar_Steer_45_Right_Loop.kf" },
		{ kGSteerREnd, false, 0.6001f, "SpecialIdle_DrvCar_Steer_45_Right_End.kf" },
		{ kGReverseStart, false, 0.4000f, "SpecialIdle_DrvCar_DriveReverse_Start.kf" },
		{ kGReverseLoop, true, 0.8334f, "SpecialIdle_DrvCar_DriveReverse_Loop.kf" },
		{ kGReverseEnd, false, 0.5000f, "SpecialIdle_DrvCar_DriveReverse_End.kf" },
		{ kGBrake, false, 1.1667f, "SpecialIdle_DrvCar_Heavy_Brake_Reaction.kf" },
		{ kGIgnition, false, 1.0000f, "SpecialIdle_DrvCar_KeyStart.kf" },
		{ kGGear, false, 0.9000f, "SpecialIdle_DrvCar_Change_Gear.kf" },
		{ kGRadio, false, 1.0667f, "SpecialIdle_DrvCar_Change_Radio.kf" },
		{ kGHorn, false, 1.0000f, "SpecialIdle_DrvCar_Horn_Press.kf" },
	};
	constexpr UInt32 kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);
	static_assert(kEntryCount == kGroupCount, "one car clip per group");
	static const char* kPackRoot = "characters\\_male\\idleanims\\drivables\\car_pack\\";
	constexpr UInt32 kApocalypticBuggyBaseLow = 0x00000ADB;
	constexpr UInt32 kHotrodBaseLow = 0x00000ADF;
	constexpr UInt32 kOldRustyCarBaseLow = 0x00000AF3;
	constexpr UInt32 kBuggy736BaseLow = 0x00000AF8;
	constexpr UInt32 kCorvegaBaseLow = 0x00000AFB;
	constexpr UInt32 kTruckFlatbedBaseLow = 0x00000AFE;
	constexpr UInt32 kHighwaymanBaseLow = 0x00000B03;
	constexpr UInt32 kPatrolCarBaseLow = 0x00000B10;
	constexpr UInt32 kDeathCarBaseLow = 0x00000B17;
	constexpr UInt32 kFormulaBaseLow = 0x00000BBB;
	constexpr UInt32 kInterceptorBaseLow = 0x00000C8A;
	constexpr UInt32 kDeSotoBaseLow = 0x00000C8C;
	constexpr UInt32 kHummerBaseLow = 0x00000CDA;
	constexpr UInt32 kTruckArmyBaseLow = 0x00000CF7;
	constexpr UInt32 kTruckFireBaseLow = 0x00000CFC;
	constexpr UInt32 kJeepArmyBaseLow = 0x00000DD0;
	static const char* kStateNames[] = {
		"none", "idle", "steerL-start", "steerL-loop", "steerL-end",
		"steerR-start", "steerR-loop", "steerR-end",
		"reverse-start", "reverse-loop", "reverse-end",
		"brake", "ignition", "gear", "radio", "horn"
	};

	struct Pack
	{
		const char* folder;
		bool built = false;
		bool buildOk = false;
		TESIdleForm* forms[kGroupCount] = {};
		Available have;
	};

	static Pack s_packs[] = {
		{"buggy\\"},
		{"hotrod\\"},
		{"old_rusty_car\\"},
		{"buggy_736\\"},
		{"highwayman\\"},
		{"patrol_car\\"},
		{"death_car\\"},
		{"formula\\"},
		{"interceptor\\"},
		{"desoto\\"},
		{""},
		{"corvega\\"},
		{"truck_flatbed\\"},
		{"hummer\\"},
		{"truck_army\\"},
		{"truck_fire\\"},
		{"jeep_army\\"},
	};
	constexpr UInt8 kHummerPack = 13;
	constexpr UInt8 kTruckArmyPack = 14;
	constexpr UInt8 kTruckFirePack = 15;
	constexpr UInt8 kJeepArmyPack = 16;
	constexpr UInt8 kPackCount = sizeof(s_packs) / sizeof(s_packs[0]);
	constexpr UInt8 kPackInvalid = 0xFF;
	enum Transition : UInt8
	{
		kTransitionNone,
		kTransitionMount,
		kTransitionDismount,
		kTransitionCount
	};
	struct TransitionEntry
	{
		const char* name;
		float length;
	};
	static const TransitionEntry kTransitions[kTransitionCount] = {
		{ "none", 0 },
		{ "get-in", 3.0f },
		{ "get-out", 3.0f },
	};
	static TESIdleForm* s_transitionForms[CarTransitionProfile::kCount][kTransitionCount] = {};
	static bool s_transitionBuilt[CarTransitionProfile::kCount] = {};
	static NiFixedString s_transitionNames[CarTransitionProfile::kCount][kTransitionCount];
	enum TransitionStage : UInt8
	{
		kTransitionClear,
		kTransitionWait,
		kTransitionRequested,
		kTransitionPlaying
	};
	constexpr UInt32 kTransitionRequestLimit = 4;
	constexpr float kTransitionRequestTimeout = 0.35f;
	constexpr float kTransitionStartTimeout = 1.5f;
	constexpr float kTransitionPlaybackGrace = 0.5f;
	static_assert(kInvalidAddon == CarAnimAssets::kInvalid);

	bool TransitionAvailable(const Rider& r)
	{
		return r.addonTransition != kInvalidAddon
			? CarAnimAssets::GetTransition(r.addonTransition) != nullptr
			: r.transitionProfile < CarTransitionProfile::kCount;
	}

	static TESIdleForm* TransitionForm(const Rider& r, UInt8 transition)
	{
		if (transition <= kTransitionNone || transition >= kTransitionCount) return nullptr;
		if (r.addonTransition != kInvalidAddon) {
			auto assets = CarAnimAssets::GetTransition(r.addonTransition);
			return assets ? assets->forms[transition] : nullptr;
		}
		return r.transitionProfile < CarTransitionProfile::kCount
			? s_transitionForms[r.transitionProfile][transition] : nullptr;
	}

	static float TransitionLength(const Rider& r, UInt8 transition)
	{
		if (transition <= kTransitionNone || transition >= kTransitionCount) return 0;
		if (r.addonTransition != kInvalidAddon) {
			auto definition = CarAnimAssets::TransitionDefinition(r.addonTransition);
			return definition ? (transition == kTransitionMount ? definition->mount.seconds : definition->dismount.seconds) : 0;
		}
		return kTransitions[transition].length;
	}

	static UInt8 ResolvePack(UInt32 baseLow)
	{
		switch (VehiclePresentation::BaseLow(baseLow)) {
			case kApocalypticBuggyBaseLow: return 0;
			case kHotrodBaseLow: return 1;
			case kOldRustyCarBaseLow: return 2;
			case kBuggy736BaseLow: return 3;
			case kCorvegaBaseLow: return 11;
			case kTruckFlatbedBaseLow: return 12;
			case kHighwaymanBaseLow: return 4;
			case kPatrolCarBaseLow: return 5;
			case kDeathCarBaseLow: return 6;
			case kFormulaBaseLow: return 7;
			case kInterceptorBaseLow: return 8;
			case kDeSotoBaseLow: return 9;
			case kHummerBaseLow: return kHummerPack;
			case kTruckArmyBaseLow: return kTruckArmyPack;
			case kTruckFireBaseLow: return kTruckFirePack;
			case kJeepArmyBaseLow: return kJeepArmyPack;
			default: return kPackInvalid;
		}
	}

	static UInt8 NamedDriver(const char* id)
	{
		static const char* names[kPackCount] = {"drivables:buggy", "drivables:hotrod",
			"drivables:old_rusty_car", "drivables:type736", "drivables:highwayman",
			"drivables:patrol_car", "drivables:death_car", "drivables:formula",
			"drivables:interceptor", "drivables:desoto", "drivables:legacy_car", "drivables:corvega",
			"drivables:truck_flatbed", "drivables:hummer", "drivables:truck_army", "drivables:truck_fire",
			"drivables:jeep_army"};
		if (id) for (UInt8 i = 0; i < kPackCount; ++i) if (!strcmp(id, names[i])) return i;
		return kPackInvalid;
	}

	static UInt8 NamedTransition(const char* id)
	{
		if (!id || strncmp(id, "drivables:", 10)) return CarTransitionProfile::kInvalid;
		for (UInt8 i = 0; i < CarTransitionProfile::kCount; ++i)
			if (!strcmp(id + 10, CarTransitionProfile::kProfiles[i].name)) return i;
		return CarTransitionProfile::kInvalid;
	}

	bool IsBuiltinDriverPack(const char* id) { return NamedDriver(id) != kPackInvalid; }
	bool IsBuiltinTransitionPack(const char* id) { return NamedTransition(id) != CarTransitionProfile::kInvalid; }
	unsigned BuiltinTransitionClipDoor(const char* id)
	{
		const UInt8 index = NamedTransition(id);
		if (index >= CarTransitionProfile::kCount) return 0;
		const auto& profile = CarTransitionProfile::kProfiles[index];
		return profile.authoredDoors & profile.driverDoor;
	}
	bool BuiltinDriverIdlePath(const char* id, char* path, unsigned capacity)
	{
		UInt8 pack = NamedDriver(id);
		if (pack >= kPackCount) return false;
		snprintf(path, capacity, "%s%s%s", kPackRoot, s_packs[pack].folder, kEntries[kGIdle].path);
		return true;
	}
	bool BuiltinTransitionPath(const char* id, bool mount, char* path, unsigned capacity)
	{
		UInt8 index = NamedTransition(id);
		if (index >= CarTransitionProfile::kCount) return false;
		const auto& profile = CarTransitionProfile::kProfiles[index];
		snprintf(path, capacity, "%s%s%s.kf", kPackRoot, profile.folder, profile.sequences[mount ? 0 : 1]);
		return true;
	}

	bool Active(const Rider& r) { return r.active; }
	bool HasPack(unsigned int baseLow) { return ResolvePack(baseLow) != kPackInvalid; }
	bool Ready(const Rider& r) { return r.active && r.everActive; }
	bool Mounting(const Rider& r)
	{
		return r.active && TransitionAvailable(r)
			&& r.transition == kTransitionMount;
	}
	bool TransitionActive(const Rider& r) { return r.active && r.transition != 0; }
	float TransitionRate(const Rider& r) { return r.transitionPlayback.Rate(); }
	float TransitionSeconds(const Rider& r)
	{
		return TransitionAvailable(r) ? TransitionLength(r, kTransitionMount) : 0;
	}

	static bool IsOurs(TESIdleForm* form)
	{
		if (!form) return false;
		if (CarAnimAssets::Owns(form)) return true;
		for (UInt32 pack = 0; pack < kPackCount; pack++)
			for (UInt32 group = 0; group < kGroupCount; group++)
				if (s_packs[pack].forms[group] == form) return true;
		for (UInt32 profile = 0; profile < CarTransitionProfile::kCount; profile++)
			for (UInt32 transition = 1; transition < kTransitionCount; transition++)
				if (s_transitionForms[profile][transition] == form) return true;
		return false;
	}

	static bool OwnsOurs(AnimData* animData)
	{
		return animData
			&& ((animData->idleAnim && IsOurs(animData->idleAnim->idleForm))
				|| (animData->queuedIdleAnim
					&& IsOurs(animData->queuedIdleAnim->idleForm)));
	}

	static void StopOurs(AnimData* animData)
	{
		IdleCleanup::Release(animData, IsOurs);
	}

	static const char* IdlePath(AnimIdle* idle)
	{
		return idle && idle->idleForm && idle->idleForm->anim.nifPath.m_data
			? idle->idleForm->anim.nifPath.m_data : "none";
	}

	static bool SequenceActive(NiControllerSequence* sequence)
	{
		return sequence && (sequence->state == NiControllerSequence::kState_Animating
			|| sequence->state == NiControllerSequence::kState_EaseIn
			|| sequence->state == NiControllerSequence::kState_TransDest);
	}

	static NiControllerSequence* FindTransitionSequence(const Rider& rider, UInt8 transition, AnimData* animData)
	{
		if (!animData || !TransitionAvailable(rider) || transition <= kTransitionNone
			|| transition >= kTransitionCount) return nullptr;
		if (animData->idleAnim && animData->idleAnim->idleForm == TransitionForm(rider, transition)
			&& animData->idleAnim->agSequence)
			return animData->idleAnim->agSequence;
		NiControllerManager* manager = animData->controllerMngr;
		if (!manager) return nullptr;
		const NiFixedString* name = rider.addonTransition != kInvalidAddon
			? CarAnimAssets::TransitionKey(rider.addonTransition, transition)
			: &s_transitionNames[rider.transitionProfile][transition];
		//0x47a520 searches the manager's interned-name map at +50
		return name && *name ? manager->GetSequenceByName(*name) : nullptr;
	}

	float TransitionDoorOpen(const Rider& r, Actor* actor)
	{
		if (!TransitionActive(r) || !r.requests) return 0;
		AnimData* data = actor && actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		NiControllerSequence* sequence = FindTransitionSequence(r, r.transition, data);
		if (!SequenceActive(sequence)) return 0;
		//0xa30970 stores the actual frequency-adjusted, cycle-clamped sample at +3c
		return Drivables::DoorAnimation::ClipOpenFraction(sequence->lastScaledTime,
			r.transition == kTransitionMount);
	}

	bool SeatTransferPending(const Rider& r, Actor* actor)
	{
		if (!TransitionActive(r)) return false;
		if (!r.requests) return true;
		AnimData* data = actor && actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		NiControllerSequence* sequence = FindTransitionSequence(r, r.transition, data);
		if (!SequenceActive(sequence)) return true;
		if (r.addonTransition != kInvalidAddon) {
			auto definition = CarAnimAssets::TransitionDefinition(r.addonTransition);
			float transfer = r.transition == kTransitionMount ? definition->mountSeatSeconds : definition->dismountSeatSeconds;
			return !std::isfinite(sequence->lastScaledTime) || sequence->lastScaledTime < transfer;
		}
		return !CarTransitionPlayback::SeatTransferReached(sequence->lastScaledTime, r.transition == kTransitionMount);
	}

	static NiControllerSequence* TransitionSequence(Rider& r, AnimData* animData)
	{
		return FindTransitionSequence(r, r.transition, animData);
	}

	static void RestoreTransitionRate(Rider& r, AnimData* animData)
	{
		if (!r.transition || !r.requests) return;
		if (NiControllerSequence* sequence = TransitionSequence(r, animData))
			sequence->frequency = 1.0f;
	}

	float TransitionBlendWeight(const Rider& r, Actor* actor, bool mount)
	{
		AnimData* data = actor && actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		NiControllerSequence* sequence = FindTransitionSequence(
			r, mount ? kTransitionMount : kTransitionDismount, data);
		if (!sequence || sequence->state == NiControllerSequence::kState_Inactive
			|| !sequence->controlledBlocks || !sequence->idTags) return 0;
		//read the weight already used by the transform blender. sequence
		//state and elapsed time do not include priority normalization or retiring idles
		for (UInt32 i = 0; i < sequence->numControlledBlocks; ++i) {
			const char* name = *sequence->idTags[i].m_kAVObjectName;
			if (!name || strcmp(name, "Bip01 Pelvis")) continue;
			return RiderAlignment::Contribution(sequence->controlledBlocks[i]);
		}
		return 0;
	}

	static void BuildForms(Pack& pack, TESIdleForm* templateIdle)
	{
		pack.built = true;
		UInt32 made = 0, missing = 0;
		char path[512];
		for (UInt32 i = 0; i < kEntryCount; i++) {
			const Entry& entry = kEntries[i];
			snprintf(path, sizeof(path), "Data\\meshes\\%s%s%s",
				kPackRoot, pack.folder, entry.path);
			if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
				missing++;
				Log("caranim: missing %s", path);
				continue;
			}
			TESIdleForm* form = (TESIdleForm*)TESForm::CreateFormByType(kFormType_TESIdleForm);
			if (!form) continue;
			form->CopyFrom(templateIdle);
			//runtime idles stay pointer-owned; AddFormToDataHandler rejects type 0x48
			snprintf(path, sizeof(path), "%s%s%s", kPackRoot, pack.folder, entry.path);
			form->anim.SetModelPath(path);
			form->data.groupFlags = TESIdleForm::eIFgf_groupIdle;
			form->data.loopMin = entry.loop ? 255 : 1;
			form->data.loopMax = entry.loop ? 255 : 1;
			form->data.flags = 0;
			form->parent = nullptr;
			form->previous = nullptr;
			form->children = nullptr;
			pack.forms[entry.group] = form;
			pack.have.group[entry.group] = true;
			made++;
		}
		pack.buildOk = pack.have.group[kGIdle];
		Log("caranim: built %u idle forms (%u missing) from %s, %s", made, missing,
			pack.folder[0] ? pack.folder : "legacy_car", pack.buildOk
				? "pack usable" : "pack unusable, falling back");
	}

	static void BuildTransitions(UInt8 selected, TESIdleForm* templateIdle)
	{
		s_transitionBuilt[selected] = true;
		const auto& profile = CarTransitionProfile::kProfiles[selected];
		UInt32 made = 0;
		char path[512];
		for (UInt32 i = 1; i < kTransitionCount; i++) {
			const char* sequence = profile.sequences[i - 1];
			s_transitionNames[selected][i] = NiFixedString::Intern(sequence);
			snprintf(path, sizeof(path), "Data\\meshes\\%s%s%s.kf", kPackRoot, profile.folder, sequence);
			if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
				Log("caranim: missing %s", path);
				continue;
			}
			TESIdleForm* form = (TESIdleForm*)TESForm::CreateFormByType(kFormType_TESIdleForm);
			if (!form) continue;
			form->CopyFrom(templateIdle);
			snprintf(path, sizeof(path), "%s%s%s.kf", kPackRoot, profile.folder, sequence);
			form->anim.SetModelPath(path);
			form->data.groupFlags = TESIdleForm::eIFgf_groupIdle;
			form->data.loopMin = 1;
			form->data.loopMax = 1;
			form->data.flags = 0;
			form->parent = nullptr;
			form->previous = nullptr;
			form->children = nullptr;
			s_transitionForms[selected][i] = form;
			made++;
		}
		Log("caranim: built %u %s transition forms", made, profile.name);
	}

	static AnimData* BodyAnimData(Actor* actor)
	{
		if (!actor || !actor->baseProcess) return nullptr;
		AnimData* animData = actor->baseProcess->GetAnimData();
		if (!IdleQueue::Live(animData, actor)) return nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (actor == (Actor*)pc && animData == pc->animData1stPerson) return nullptr;
		return animData;
	}

	static void RestoreTransitionBlend(Rider& r, AnimData* animData)
	{
		if (!r.noBlendHeld) return;
		if (r.idle.Current(animData)) animData->noBlend = r.savedNoBlend;
		Log("caranim: transition no-blend restored %u",
			r.savedNoBlend);
		r.noBlendHeld = false;
	}

	namespace HandoffTrace
	{
		constexpr UInt32 kFrames = 6, kWindows = 8, kSlots = 4, kBones = 5, kBlockLimit = 256;
		struct Sequence
		{
			char name[80] = {};
			UInt32 state = 0;
			float sample = 0, end = 0, weight = 0;
			float bones[kBones] = { -1, -1, -1, -1, -1 };
		};
		struct Frame
		{
			UInt32 tick = 0;
			char queued[96] = {};
			Sequence slots[kSlots];
		};
		static Frame s_frames[kFrames];
		static UInt32 s_count = 0, s_windows = 0, s_tick = 0, s_ref = 0;
		static UInt8 s_from = kSNone, s_to = kSNone;
		static bool s_recording = false;

		static void ReadSequence(Sequence& out, NiControllerSequence* sequence)
		{
			out = Sequence();
			snprintf(out.name, sizeof(out.name), "%s", sequence && sequence->sequenceName
				? sequence->sequenceName : "none");
			if (!sequence) return;
			out.state = sequence->state;
			out.sample = sequence->lastScaledTime;
			out.end = sequence->endKeyTime;
			out.weight = sequence->weight;
			if (!sequence->controlledBlocks || !sequence->idTags
				|| sequence->numControlledBlocks > kBlockLimit) return;
			const char* names[kBones] = { "Bip01 Pelvis", "Bip01 L Foot", "Bip01 R Foot",
				"Bip01 L Hand", "Bip01 R Hand" };
			for (UInt32 i = 0; i < sequence->numControlledBlocks; ++i) {
				const char* name = *sequence->idTags[i].m_kAVObjectName;
				if (!name) continue;
				for (UInt32 bone = 0; bone < kBones; ++bone)
					if (!strcmp(name, names[bone]))
						out.bones[bone] = RiderAlignment::Contribution(sequence->controlledBlocks[i]);
			}
		}

		static void Flush()
		{
			if (s_count) {
				const char* roles[kSlots] = { "current", "special", "base", "move" };
				Log("carhandoff: ref %08X window %u %s -> %s samples %u (bones pelvis/Lfoot/Rfoot/Lhand/Rhand)",
					s_ref, s_windows, kStateNames[s_from], kStateNames[s_to], s_count);
				for (UInt32 row = 0; row < s_count; ++row)
					for (UInt32 slot = 0; slot < kSlots; ++slot) {
						const Frame& frame = s_frames[row];
						const Sequence& seq = frame.slots[slot];
						Log("carhandoff: frame %u %s %s state %u t %.3f/%.3f weight %.3f bones %.3f/%.3f/%.3f/%.3f/%.3f queued %s",
							frame.tick, roles[slot], seq.name, seq.state, seq.sample, seq.end, seq.weight,
							seq.bones[0], seq.bones[1], seq.bones[2], seq.bones[3], seq.bones[4], frame.queued);
					}
			}
			s_count = 0;
			s_recording = false;
		}

		static void Sample(AnimData* data)
		{
			if (s_count >= kFrames) return;
			Frame& frame = s_frames[s_count++];
			frame.tick = s_tick;
			snprintf(frame.queued, sizeof(frame.queued), "%s", IdlePath(data->queuedIdleAnim));
			ReadSequence(frame.slots[0], data->idleAnim ? data->idleAnim->agSequence : nullptr);
			ReadSequence(frame.slots[1], data->animSequence[AnimData::kSequence_SpecialIdle]);
			ReadSequence(frame.slots[2], data->animSequence[AnimData::kSequence_Idle]);
			ReadSequence(frame.slots[3], data->animSequence[AnimData::kSequence_Movement]);
		}

		static void Begin(AnimData* data, UInt8 from, UInt8 to)
		{
			if (!data->actor || data->actor != (Actor*)PlayerCharacter::GetSingleton()) return;
			Flush();
			if (s_windows >= kWindows) return;
			++s_windows;
			s_ref = data->actor->refID;
			s_from = from; s_to = to; s_tick = 0;
			s_recording = true;
			Sample(data);
		}

		static void Advance(AnimData* data)
		{
			if (!s_recording || data->actor != (Actor*)PlayerCharacter::GetSingleton()) return;
			++s_tick;
			//copy the first four frames and a settled sample; emit once, not from each frame
			if (s_tick <= 4 || s_tick == 20) Sample(data);
			if (s_tick >= 20) Flush();
		}

		static void Reset(Actor* actor, bool newRide)
		{
			if (actor != (Actor*)PlayerCharacter::GetSingleton()) return;
			Flush();
			if (newRide) s_windows = 0;
		}
	}

	static void Play(Rider& r, AnimData* animData, UInt8 before,
		UInt8 state, UInt8 group)
	{
		if (group >= kGroupCount) {
			Finish(r.machine);
			return;
		}
		TESIdleForm* form = nullptr;
		bool loop = kEntries[group].loop;
		float seconds = kEntries[group].length;
		if (r.addonDriver != kInvalidAddon) {
			auto assets = CarAnimAssets::GetDriver(r.addonDriver);
			auto definition = CarAnimAssets::DriverDefinition(r.addonDriver);
			if (assets && definition) {
				form = assets->forms[group];
				loop = definition->clips[group].loop;
				seconds = definition->clips[group].seconds;
			}
		}
		else if (r.pack < kPackCount) form = s_packs[r.pack].forms[group];
		if (!form) {
			Finish(r.machine);
			return;
		}
		HandoffTrace::Begin(animData, before, state);
		Log("caranim: %s -> %s (%s)", kStateNames[before], kStateNames[state],
			form->anim.nifPath.m_data ? form->anim.nifPath.m_data : "?");
		r.current = form;
		r.currentLoop = loop;
		r.requests = 0;
		r.retry = 0;
		r.seenActive = false;
		r.oneshotCap = loop ? 0 : seconds + 0.75f;
		if (r.currentLoop && IdleQueue::Playing(animData, form)) {
			r.seenActive = true;
			return;
		}
		if (!r.idle.Ready(animData, animData->actor)) return;
		r.requests = 1;
		r.retry = 0.25f;
		r.idle.Submit(animData, form);
	}

	static void Done(Rider& r)
	{
		Finish(r.machine);
		r.current = nullptr;
		r.currentLoop = false;
		r.requests = 0;
		r.retry = 0;
		r.seenActive = false;
		r.oneshotCap = 0;
		r.transitionStage = kTransitionClear;
		r.transitionTime = 0;
		r.transitionStageTime = 0;
	}

	static void ArmTransition(Rider& r, Actor* actor, UInt8 transition)
	{
		r.machine = Machine();
		r.current = nullptr;
		r.currentLoop = false;
		r.requests = 0;
		r.retry = 0;
		r.seenActive = false;
		r.oneshotCap = 0;
		r.transition = transition;
		r.transitionStage = kTransitionClear;
		r.transitionTime = 0;
		r.transitionStageTime = 0;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		bool player = pc && actor == (Actor*)pc;
		r.transitionPlayback.Begin(player && pc->pcInCombat,
			player && Drivables::RideControls::ControlHeld(Drivables::RideControls::kActivate));
	}

	static void ClearTransitionSlot(Rider& r, Actor* actor, AnimData* animData)
	{
		Log("caranim: car transition %s clears slot active %s queued %s",
			kTransitions[r.transition].name, IdlePath(animData->idleAnim),
			IdlePath(animData->queuedIdleAnim));
		auto continuation = Drivables::RideContinuation::Capture(actor, animData);
		StopOurs(animData);
		if (!Drivables::RideContinuation::Current(continuation)) return;
		r.current = nullptr;
		r.currentLoop = false;
		r.transitionStage = kTransitionWait;
		r.transitionStageTime = 0;
	}

	static bool PlayTransition(Rider& r, AnimData* animData)
	{
		if (!TransitionAvailable(r)
			|| r.transition <= kTransitionNone || r.transition >= kTransitionCount) {
			r.transition = kTransitionNone;
			Done(r);
			return false;
		}
		const TransitionEntry& entry = kTransitions[r.transition];
		TESIdleForm* form = TransitionForm(r, r.transition);
		if (!form) {
			Log("caranim: car transition %s unavailable", entry.name);
			r.transition = kTransitionNone;
			Done(r);
			return false;
		}
		if (!r.idle.Ready(animData, animData->actor)) return false;
		r.idle.Bind(animData);
		r.current = form;
		r.currentLoop = false;
		r.requests++;
		r.retry = 0;
		r.transitionStage = kTransitionRequested;
		r.transitionStageTime = 0;
		Log("caranim: car transition %s request %u (%s)", entry.name, r.requests,
			form->anim.nifPath.m_data ? form->anim.nifPath.m_data : "?");
		if (!r.noBlendHeld) {
			r.savedNoBlend = animData->noBlend;
			r.noBlendHeld = true;
			Log("caranim: car transition %s holds no-blend through queued start (was %u)",
				entry.name, r.savedNoBlend);
		}
		animData->noBlend = 1;
		return r.idle.Submit(animData, form);
	}

	static bool ObserveTransitionStart(Rider& r, AnimData* animData)
	{
		if (!r.requests) return false;
		NiControllerSequence* sequence = TransitionSequence(r, animData);
		if (!SequenceActive(sequence)) return false;
		sequence->frequency = TransitionRate(r);
		RestoreTransitionBlend(r, animData);
		r.seenActive = true;
		if (sequence->state == NiControllerSequence::kState_Animating)
			r.everActive = true;
		r.transitionStage = kTransitionPlaying;
		r.transitionStageTime = 0;
		Log("caranim: car transition %s active on request %u after %.2fs, seq state %u rate %.2f",
			kTransitions[r.transition].name, r.requests, r.transitionTime,
			sequence->state, TransitionRate(r));
		return true;
	}

	static void FinishTransition(Rider& r, AnimData* animData, bool started, bool sampledEnd = false)
	{
		UInt8 transition = r.transition;
		RestoreTransitionRate(r, animData);
		RestoreTransitionBlend(r, animData);
		Log("caranim: car transition %s %s after %.2fs",
			kTransitions[transition].name, started ? "done" : "failed to start",
			r.transitionTime);
		if (started && (sampledEnd || r.transitionStageTime
			> TransitionLength(r, transition) + kTransitionPlaybackGrace)
			&& OwnsOurs(animData)) {
			auto continuation = Drivables::RideContinuation::Capture(animData->actor, animData);
			StopOurs(animData);
			if (!Drivables::RideContinuation::Current(continuation)) return;
		}
		bool cancel = !started && r.idle.queued.Matches(animData->queuedIdleAnim) && r.idle.queued.form == r.current;
		r.transition = kTransitionNone;
		Done(r);
		if (cancel) r.idle.Withdraw(animData);
	}

	static void UpdateTransition(Rider& r, Actor* actor, AnimData* animData, float dt)
	{
		if (!r.transition) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		bool player = pc && actor == (Actor*)pc;
		bool combat = player && pc->pcInCombat;
		if (r.transitionPlayback.Update(combat, player && Drivables::RideControls::ControlHeld(Drivables::RideControls::kActivate)))
			Log("caranim: car transition %s accelerated to %.2fx (%s)",
				kTransitions[r.transition].name, TransitionRate(r), combat ? "combat" : "E");
		r.transitionTime += dt;
		r.transitionStageTime += dt;
		if (IdleHandover::ForeignBusy(animData, IsOurs)) {
			r.transitionStage = kTransitionClear;
			if (r.transitionTime >= kTransitionStartTimeout) FinishTransition(r, animData, false);
			return;
		}

		if (r.transitionStage == kTransitionClear) {
			ClearTransitionSlot(r, actor, animData);
			return;
		}
		if (r.transitionStage != kTransitionPlaying
			&& ObserveTransitionStart(r, animData)) return;
		if (r.transitionStage == kTransitionWait) {
			if (r.transitionTime >= kTransitionStartTimeout) FinishTransition(r, animData, false);
			else PlayTransition(r, animData);
			return;
		}
		if (r.transitionStage == kTransitionPlaying) {
			NiControllerSequence* sequence = TransitionSequence(r, animData);
			bool active = SequenceActive(sequence);
			if (active) {
				//the engine accumulates each delta at this rate; leave offset and sampled time alone
				sequence->frequency = TransitionRate(r);
			}
			if (!r.everActive && sequence
				&& sequence->state == NiControllerSequence::kState_Animating) {
				r.everActive = true;
				Log("caranim: car transition %s fully blended after %.2fs",
					kTransitions[r.transition].name, r.transitionTime);
			}
			bool sampledEnd = sequence && sequence->state == NiControllerSequence::kState_Animating
				&& TransitionRate(r) > 1.0f
				&& CarTransitionPlayback::ReachedEnd(sequence->lastScaledTime,
					sequence->beginKeyTime, sequence->endKeyTime);
			if (!sampledEnd && r.transitionStageTime <= TransitionLength(r, r.transition)
				+ kTransitionPlaybackGrace
				&& active) return;
			FinishTransition(r, animData, true, sampledEnd);
			return;
		}

		bool queued = animData->queuedIdleAnim
			&& animData->queuedIdleAnim->idleForm == r.current;
		if (r.transitionTime < kTransitionStartTimeout
			&& r.transitionStageTime < kTransitionRequestTimeout) return;
		if (r.requests >= kTransitionRequestLimit
			|| r.transitionTime >= kTransitionStartTimeout) {
			FinishTransition(r, animData, false);
			return;
		}
		Log("caranim: car transition %s request %u %s after %.2fs",
			kTransitions[r.transition].name, r.requests,
			queued ? "stayed queued" : "was dropped", r.transitionStageTime);
		ClearTransitionSlot(r, actor, animData);
	}

	bool Begin(Rider& r, Actor* actor, TESIdleForm* templateIdle,
		unsigned int vehicleBaseLow, bool animateMount)
	{
		if (!templateIdle) return false;
		UInt8 selected = ResolvePack(vehicleBaseLow);
		if (selected >= kPackCount) return false;
		Pack& pack = s_packs[selected];
		if (!pack.built) BuildForms(pack, templateIdle);
		if (!pack.buildOk) return false;
		UInt8 transitionProfile = CarTransitionProfile::Find(vehicleBaseLow);
		bool playerTransition = transitionProfile < CarTransitionProfile::kCount
			&& actor == (Actor*)PlayerCharacter::GetSingleton();
		if (playerTransition && !s_transitionBuilt[transitionProfile])
			BuildTransitions(transitionProfile, templateIdle);
		HandoffTrace::Reset(actor, true);
		r = Rider();
		r.active = true;
		r.pack = selected;
		if (playerTransition && s_transitionForms[transitionProfile][kTransitionMount]
			&& s_transitionForms[transitionProfile][kTransitionDismount]) {
			r.transitionProfile = transitionProfile;
			if (animateMount) ArmTransition(r, actor, kTransitionMount);
			Log("caranim: %s transitions selected, get-in %s, get-out enabled",
				CarTransitionProfile::kProfiles[transitionProfile].name,
				animateMount ? "armed" : "skipped");
		}
		return true;
	}

	bool HasProfilePack(unsigned int fullBase, const Drivables::Config& config)
	{
		if (config.driverPack[0]) return IsBuiltinDriverPack(config.driverPack)
			|| CarAnimAssets::FindDriver(config.driverPack) != CarAnimAssets::kInvalid;
		return !config.qualifiedForms && HasPack(Drivables::BuiltinVehicleLow(fullBase));
	}

	bool GetTransitionProfile(unsigned int fullBase, const Drivables::Config& config,
		CarTransitionProfile::Profile& profile)
	{
		if (config.transitionPack[0]) {
			UInt8 named = NamedTransition(config.transitionPack);
			if (named < CarTransitionProfile::kCount) {
				profile = CarTransitionProfile::kProfiles[named];
				return true;
			}
			auto definition = CarAnimAssets::TransitionDefinition(CarAnimAssets::FindTransition(config.transitionPack));
			if (!definition) return false;
			profile = {fullBase, definition->id.c_str(), "", {definition->mountSequence.c_str(),
				definition->dismountSequence.c_str()}, definition->standing[0], definition->standing[1],
				definition->standing[2], definition->authoredDoors};
			return true;
		}
		if (config.qualifiedForms || config.driverPack[0]) return false;
		UInt8 legacy = CarTransitionProfile::Find(Drivables::BuiltinVehicleLow(fullBase));
		if (legacy >= CarTransitionProfile::kCount) return false;
		profile = CarTransitionProfile::kProfiles[legacy];
		return true;
	}

	bool DriverClipAvailable(unsigned int fullBase, const Drivables::Config& config, unsigned char missingDoors)
	{
		if (config.transitionPack[0]) {
			UInt8 named = NamedTransition(config.transitionPack);
			if (named < CarTransitionProfile::kCount)
				return CarTransitionProfile::DriverClipAvailable(CarTransitionProfile::kProfiles[named].baseLow, missingDoors);
			auto definition = CarAnimAssets::TransitionDefinition(CarAnimAssets::FindTransition(config.transitionPack));
			return definition && (!definition->requiresDriverDoor
				|| (Drivables::DoorDamage::PresentMask(definition->authoredDoors, missingDoors) & Drivables::DoorDamage::kLeft));
		}
		UInt32 legacy = Drivables::BuiltinVehicleLow(fullBase);
		return !config.qualifiedForms && !config.driverPack[0] && CarTransitionProfile::Supported(legacy)
			&& CarTransitionProfile::DriverClipAvailable(legacy, missingDoors);
	}

	bool BeginProfile(Rider& r, Actor* actor, TESIdleForm* source,
		unsigned int fullBase, const Drivables::Config& config, bool animateMount)
	{
		if (!actor || !source || source->typeID != kFormType_TESIdleForm) return false;
		static bool busy = false;
		if (busy) return false;
		struct Guard { bool& active; ~Guard() { active = false; } } guard{busy};
		busy = true;
		UInt32 legacy = Drivables::BuiltinVehicleLow(fullBase);
		UInt8 selected = config.driverPack[0] ? NamedDriver(config.driverPack)
			: config.qualifiedForms ? kPackInvalid : ResolvePack(legacy);
		bool authoredDriver = config.driverPack[0] && selected == kPackInvalid;
		if (!authoredDriver && selected == kPackInvalid) return false;
		auto continuation = Drivables::RideContinuation::Capture(actor);
		auto driver = authoredDriver ? CarAnimAssets::FindDriver(config.driverPack) : CarAnimAssets::kInvalid;
		if (authoredDriver && !CarAnimAssets::PrepareDriver(driver, source)) return false;
		if (!authoredDriver) {
			if (!s_packs[selected].built) BuildForms(s_packs[selected], source);
			if (!s_packs[selected].buildOk) return false;
		}
		if (!Drivables::RideContinuation::Current(continuation)) return false;
		auto transition = CarAnimAssets::kInvalid;
		UInt8 nativeTransition = CarTransitionProfile::kInvalid;
		//an npc driver gets the same clips for its exit, a pack it cannot load leaves it the plain step out
		bool player = actor == static_cast<Actor*>(PlayerCharacter::GetSingleton());
		if (config.transitionPack[0]) {
			nativeTransition = NamedTransition(config.transitionPack);
			if (nativeTransition == CarTransitionProfile::kInvalid) {
				transition = CarAnimAssets::FindTransition(config.transitionPack);
				if (!CarAnimAssets::PrepareTransition(transition, source)) {
					if (player) return false;
					transition = CarAnimAssets::kInvalid;
				}
			}
		} else if (!config.qualifiedForms && !config.driverPack[0])
			nativeTransition = CarTransitionProfile::Find(legacy);
		if (nativeTransition < CarTransitionProfile::kCount) {
			if (!s_transitionBuilt[nativeTransition]) BuildTransitions(nativeTransition, source);
			if (!s_transitionForms[nativeTransition][kTransitionMount] || !s_transitionForms[nativeTransition][kTransitionDismount]) {
				if (config.transitionPack[0] && player) return false;
				nativeTransition = CarTransitionProfile::kInvalid;
			}
		}
		if (!Drivables::RideContinuation::Current(continuation)) return false;
		HandoffTrace::Reset(actor, true);
		r = Rider();
		r.active = true;
		r.pack = selected;
		r.addonDriver = driver;
		r.addonTransition = transition;
		r.transitionProfile = nativeTransition;
		if (animateMount && TransitionAvailable(r)) ArmTransition(r, actor, kTransitionMount);
		return true;
	}

	void Suspend(Rider& r, Actor* actor)
	{
		if (!r.active) return;
		HandoffTrace::Reset(actor, false);
		AnimData* animData = actor && actor->baseProcess
			? actor->baseProcess->GetAnimData() : nullptr;
		RestoreTransitionRate(r, animData);
		RestoreTransitionBlend(r, animData);
		auto continuation = Drivables::RideContinuation::Capture(actor, animData);
		StopOurs(animData);
		if (!Drivables::RideContinuation::Current(continuation)) return;
		UInt8 selected = r.pack;
		UInt8 transitionProfile = r.transitionProfile;
		unsigned short addonDriver = r.addonDriver, addonTransition = r.addonTransition;
		r = Rider();
		r.active = true;
		r.pack = selected;
		r.transitionProfile = transitionProfile;
		r.addonDriver = addonDriver;
		r.addonTransition = addonTransition;
	}

	void End(Rider& r, Actor* actor)
	{
		if (!r.active) return;
		HandoffTrace::Reset(actor, false);
		AnimData* animData = actor && actor->baseProcess
			? actor->baseProcess->GetAnimData() : nullptr;
		RestoreTransitionRate(r, animData);
		RestoreTransitionBlend(r, animData);
		if (animData)
			Log("caranim: stop ref %08X active %s state %u queued %s state %u",
				actor->refID, IdlePath(animData->idleAnim),
				animData->idleAnim && animData->idleAnim->agSequence
					? animData->idleAnim->agSequence->state : 0,
				IdlePath(animData->queuedIdleAnim),
				animData->queuedIdleAnim && animData->queuedIdleAnim->agSequence
					? animData->queuedIdleAnim->agSequence->state : 0);
		auto continuation = Drivables::RideContinuation::Capture(actor, animData);
		StopOurs(animData);
		if (!Drivables::RideContinuation::Current(continuation)) return;
		r = Rider();
		Log("caranim: pack ended, owned idle remaining %u", OwnsOurs(animData) ? 1u : 0u);
	}

	void NotifyGear(Rider& r)
	{
		if (r.active) CarAnimPolicy::NotifyGear(r.machine);
	}

	void NotifyRadio(Rider& r)
	{
		if (r.active) CarAnimPolicy::NotifyRadio(r.machine);
	}

	void NotifyHorn(Rider& r)
	{
		if (r.active) CarAnimPolicy::NotifyHorn(r.machine);
	}

	float BeginDismount(Rider& r, Actor* actor, float rate)
	{
		if (!r.active || !TransitionAvailable(r)
			|| !TransitionForm(r, kTransitionDismount))
			return 0;
		ArmTransition(r, actor, kTransitionDismount);
		r.transitionPlayback.Pace(rate);
		Log("caranim: car transition get-out armed");
		return TransitionLength(r, kTransitionDismount);
	}

	float TransitionBudget(const Rider& r)
	{
		return r.transition ? TransitionLength(r, r.transition) + kTransitionStartTimeout + kTransitionPlaybackGrace : 0;
	}

	const char* DismountClip(const Rider& r)
	{
		TESIdleForm* form = TransitionForm(r, kTransitionDismount);
		return form && form->anim.nifPath.m_data ? form->anim.nifPath.m_data : "no get-out clip";
	}

	void Update(Rider& r, Actor* actor, const Signals& in, float dt)
	{
		if (!r.active) return;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		AnimData* animData = BodyAnimData(actor);
		if (!animData) {
			AnimData* rawAnimData = actor && actor->baseProcess
				? actor->baseProcess->GetAnimData() : nullptr;
			RestoreTransitionBlend(r, rawAnimData);
			if (r.transition) {
				r.transitionTime += dt;
				if (r.transitionTime > TransitionLength(r, r.transition)
					+ kTransitionStartTimeout) {
					RestoreTransitionRate(r, rawAnimData);
					Log("caranim: car transition %s timed out without body anim data",
						kTransitions[r.transition].name);
					r.transition = kTransitionNone;
					Done(r);
				}
			}
			return;
		}
		if (r.idle.Bind(animData)) {
			r.noBlendHeld = false;
			r.requests = 0;
			r.seenActive = false;
			r.retry = 0;
			if (r.transition) r.transitionStage = kTransitionClear;
		}
		if (r.transition) {
			UpdateTransition(r, actor, animData, dt);
			return;
		}
		HandoffTrace::Advance(animData);
		Advance(r.machine, dt);
		UInt8 before = r.machine.state;

		if (!r.idle.Observe(animData, dt)) return;
		bool playingOurs = IdleQueue::Playing(animData, r.current);
		if (playingOurs) {
			r.seenActive = true;
			r.everActive = true;
			r.retry = 0;
			NiControllerSequence* sequence = animData->idleAnim->agSequence;
			//queue while the outgoing pose still contributes; native loading/blending owns the swap
			if (!r.currentLoop && !animData->queuedIdleAnim && sequence
				&& sequence->state == NiControllerSequence::kState_Animating
				&& sequence->cycleType == NiControllerSequence::kCycle_Clamp
				&& HandoffDue(sequence->lastScaledTime, sequence->beginKeyTime, sequence->endKeyTime))
				Done(r);
		} else if (r.current) r.retry -= dt;
		bool leaving = animData->idleAnim && animData->idleAnim->idleForm == r.current && animData->idleAnim->agSequence
			&& animData->idleAnim->agSequence->state == NiControllerSequence::kState_EaseOut;
		if (r.current && !r.currentLoop && (r.machine.stateTime > r.oneshotCap || (!playingOurs && !leaving && (r.seenActive || (r.requests >= 4 && !animData->queuedIdleAnim && r.retry <= 0))))) {
			bool pending = r.idle.queued.Matches(animData->queuedIdleAnim) && r.idle.queued.form == r.current;
			Done(r);
			if (pending) {
				r.idle.Withdraw(animData);
				return;
			}
		}

		const Available* available = nullptr;
		if (r.addonDriver != kInvalidAddon) {
			if (auto assets = CarAnimAssets::GetDriver(r.addonDriver)) available = &assets->have;
		}
		else if (r.pack < kPackCount) available = &s_packs[r.pack].have;
		if (!available) return;
		Decision d = Step(r.machine, in, dt, *available);
		if (d.request) {
			if (d.interrupt && OwnsOurs(animData)) {
				auto continuation = Drivables::RideContinuation::Capture(actor, animData);
				StopOurs(animData);
				if (!Drivables::RideContinuation::Current(continuation)) return;
			}
			Play(r, animData, before, d.state, d.group);
			return;
		}
		if (!r.current || playingOurs || leaving || r.retry > 0 || (!r.seenActive && r.requests >= 4)
			|| !r.idle.Ready(animData, actor)) return;
		++r.requests;
		r.retry = r.seenActive ? 0.05f : 0.25f;
		r.idle.Submit(animData, r.current);
	}
}
