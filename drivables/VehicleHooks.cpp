#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameEffects.h"
#include "nvse/nvse/SafeWrite.h"
#include "VehicleHooks.h"
#include "VehicleProfiles.h"
#include "Log.h"

namespace Drivables::VehicleHooks
{
	constexpr UInt32 kAddr_CreatureActivateSlot = 0x1048F5C + 0x124;
	constexpr UInt32 kAddr_CreatureMoveSlot = 0x10870AC + 0x250;
	constexpr UInt32 kAddr_CreatureLoad3DSlot = 0x10870AC + 0x1C8;
	constexpr UInt32 kAddr_CreatureGetAnimationSlot = 0x10870AC + 0x1E4;
	constexpr UInt32 kAddr_CreatureMagicTargetSlot = 0x1087014;
	constexpr UInt32 kAddr_ContainerActivateSlot = 0x102AEB4 + 0x124;
	constexpr UInt32 kAddr_ActivatorActivateSlot = 0x1029E80;
	constexpr UInt32 kAddr_NpcActivateSlot = 0x104A2F4 + 0x124;
	constexpr UInt32 kAddr_VATSLoSCallSite = 0x7F54B1;
	constexpr UInt32 kInvalidVehicleAnimData = 0x44;

	typedef char (__thiscall* CreatureActivateFn)(TESForm*, TESObjectREFR*, TESObjectREFR*, UInt8, TESForm*, UInt32);
	typedef bhkCharacterController* (__thiscall* ActorMoveFn)(Actor*, float, NiVector3*, UInt32);
	typedef NiAVObject* (__thiscall* ActorLoad3DFn)(Actor*, bool);
	typedef AnimData* (__thiscall* ActorGetAnimationFn)(Actor*);
	typedef bool (__thiscall* CreatureMagicTargetFn)(MagicTarget*, MagicCaster*, MagicItem*, ActiveEffect*, bool);
	typedef bool (__thiscall* VATSLoSFn)(Actor*, UInt32, TESObjectREFR*, UInt32, void*, UInt32);

	static UInt32 s_canaryPre = 0;
	static CreatureActivateFn s_originalCreatureActivate = nullptr;
	static UInt32 s_canaryPost = 0;
	static CreatureActivateFn s_originalCreatureActivateBackup = nullptr;
	static CreatureActivateFn s_originalContainerActivate = nullptr;
	static CreatureActivateFn s_originalNpcActivate = nullptr;
	static CreatureActivateFn s_originalActivatorActivate = nullptr;
	static ActorMoveFn s_originalCreatureMove = nullptr;
	static ActorLoad3DFn s_originalCreatureLoad3D = nullptr;
	static ActorGetAnimationFn s_originalCreatureGetAnimation = nullptr;
	static CreatureMagicTargetFn s_originalCreatureMagicTarget = nullptr;
	static UInt32 s_mainThreadId = 0;
	static VATSLoSFn s_originalVATSLoS = nullptr;
	static UInt32 s_hookBackups[4] = {};
	static ActivationHook s_activateHook = nullptr;
	static MoveHook s_moveHook = nullptr;
	static Load3DHook s_load3DHook = nullptr;
	static volatile LONG s_badAnimRefID = 0;
	static volatile LONG s_badAnimProcess = 0;
	static volatile LONG s_badAnimHits = 0;

	static CreatureActivateFn OriginalActivate()
	{
		if (s_originalCreatureActivate != s_originalCreatureActivateBackup
			&& s_originalCreatureActivateBackup) {
			Log("CORRUPTION: activate original %08X backup %08X canaries %08X/%08X",
				(UInt32)s_originalCreatureActivate, (UInt32)s_originalCreatureActivateBackup,
				s_canaryPre, s_canaryPost);
			s_originalCreatureActivate = s_originalCreatureActivateBackup;
		}
		return s_originalCreatureActivate;
	}

	static AnimData* __fastcall CreatureGetAnimationHook(Actor* actor, void*)
	{
		//0x8b70d0 reads actor+0x68 then its leaf animation getter; high process returns +0x1c0
		AnimData* animData = s_originalCreatureGetAnimation(actor);
		if ((UInt32)animData != kInvalidVehicleAnimData
			|| !actor || !IsWorkerVehicleBase(actor->baseForm))
			return animData;
		InterlockedExchange(&s_badAnimProcess, (LONG)actor->baseProcess);
		InterlockedIncrement(&s_badAnimHits);
		InterlockedExchange(&s_badAnimRefID, (LONG)actor->refID);
		return nullptr;
	}

	void DrainAnimationGuard(UInt32 frame)
	{
		static UInt32 lastLogFrame = 0;
		if (!s_badAnimRefID || frame - lastLogFrame < 30) return;
		LONG refID = InterlockedExchange(&s_badAnimRefID, 0);
		LONG process = InterlockedExchange(&s_badAnimProcess, 0);
		LONG hits = InterlockedExchange(&s_badAnimHits, 0);
		lastLogFrame = frame;
		Log("vehicle animdata guard: rejected %08X for %08X process %08X (%ld hits)",
			kInvalidVehicleAnimData, (UInt32)refID, (UInt32)process, hits);
	}

	void Observe(const char* when)
	{
		static bool reportedMoveOwner = false;
		static bool reportedActivateOwner = false;
		UInt32 slot = *(UInt32*)kAddr_CreatureMoveSlot;
		if (!reportedMoveOwner && slot != (UInt32)s_moveHook) {
			reportedMoveOwner = true;
			Log("hooks: move slot owned by later hook %08X at %s, leaving chain intact",
				slot, when);
		}
		slot = *(UInt32*)kAddr_CreatureActivateSlot;
		if (!reportedActivateOwner && slot != (UInt32)s_activateHook) {
			reportedActivateOwner = true;
			Log("hooks: activate slot owned by later hook %08X at %s, leaving chain intact",
				slot, when);
		}
		slot = *(UInt32*)kAddr_CreatureLoad3DSlot;
		if (s_originalCreatureLoad3D && slot != (UInt32)s_load3DHook) {
			static UInt32 reportedOwner = 0;
			if (reportedOwner != slot) {
				reportedOwner = slot;
				Log("hooks: load3d slot owned by later hook %08X at %s, leaving chain intact",
					slot, when);
			}
		}
	}

	static bool __fastcall CreatureMagicTargetHook(MagicTarget* target, void*, MagicCaster* caster,
		MagicItem* magicItem, ActiveEffect* activeEffect, bool arg4)
	{
		auto original = s_originalCreatureMagicTarget;
		if (!original || !target || !activeEffect) return false;

		//targetself reads the current spell again after the effect captured it
		if (!magicItem) magicItem = activeEffect->magicItem;
		if (!magicItem) return false;

		Actor* actor = target->GetActor();
		if (actor && GetCurrentThreadId() != s_mainThreadId) {
			if (IsWorkerVehicleBase(actor->baseForm)) return false;
		} else if (actor && IsRegisteredVehicleActor(actor)) {
			constexpr UInt32 kMaxBlockedLogs = 16;
			static UInt32 blockedLogs = 0;
			if (blockedLogs < kMaxBlockedLogs) {
				++blockedLogs;
				UInt32 refID = actor->refID;
				Log("status: blocked type %u on vehicle %08X", magicItem->GetType(), refID);
			} else if (blockedLogs == kMaxBlockedLogs) {
				++blockedLogs;
				Log("status: further effect blocks suppressed");
			}
			return false;
		}
		return original(target, caster, magicItem, activeEffect, arg4);
	}

	static bool __fastcall VATSLoSHook(Actor* pc, void*, UInt32 a1, TESObjectREFR* target, UInt32 a3, void* segView, UInt32 a5)
	{
		if (target && IsRegisteredVehicleActor(target)) return false;
		return s_originalVATSLoS(pc, a1, target, a3, segView, a5);
	}

	static void HealHookPointers()
	{
		if (s_hookBackups[0]) s_originalCreatureActivate = (CreatureActivateFn)s_hookBackups[0];
		if (s_hookBackups[1]) s_originalCreatureMove = (ActorMoveFn)s_hookBackups[1];
		if (s_hookBackups[2]) s_originalCreatureMagicTarget = (CreatureMagicTargetFn)s_hookBackups[2];
		if (s_hookBackups[3]) s_originalVATSLoS = (VATSLoSFn)s_hookBackups[3];
	}

	void CheckIntegrity()
	{
		bool canaryBad = s_canaryPre != 0xC0FFEE01 || s_canaryPost != 0xC0FFEE02;
		bool ptrBad = s_originalCreatureActivateBackup
			&& s_originalCreatureActivate != s_originalCreatureActivateBackup;
		bool formsBad = VehicleProfiles::WorkerBaseCount()
			&& VehicleProfiles::BaseForms().size() != VehicleProfiles::WorkerBaseCount();
		if (!canaryBad && !ptrBad && !formsBad) return;
		Log("CORRUPTION: canary %d ptr %d forms %d (size %u expect %u) original %08X",
			canaryBad ? 1 : 0, ptrBad ? 1 : 0, formsBad ? 1 : 0,
			(UInt32)VehicleProfiles::BaseForms().size(), VehicleProfiles::WorkerBaseCount(),
			(UInt32)s_originalCreatureActivate);
		const UInt32 current[] = { (UInt32)s_originalCreatureActivate,
			(UInt32)s_originalCreatureActivateBackup, (UInt32)s_originalCreatureMove,
			(UInt32)s_originalCreatureMagicTarget, (UInt32)s_originalVATSLoS };
		const UInt32 saved[] = { s_hookBackups[0], s_hookBackups[1],
			s_hookBackups[2], s_hookBackups[3] };
		Log("CORRUPTION: hooks activate %08X backup %08X move %08X magic %08X vats %08X",
			current[0], current[1], current[2], current[3], current[4]);
		Log("CORRUPTION: saved activate %08X move %08X magic %08X vats %08X",
			saved[0], saved[1], saved[2], saved[3]);
		s_canaryPre = 0xC0FFEE01;
		s_canaryPost = 0xC0FFEE02;
		HealHookPointers();
		if (formsBad)
			VehicleProfiles::RecoverBaseForms();
	}

	char Activate(TESForm* base, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5)
	{
		return OriginalActivate()(base, target, activator, arg3, arg4, arg5);
	}

	char ContainerActivate(TESForm* base, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5)
	{
		return s_originalContainerActivate(base, target, activator, arg3, arg4, arg5);
	}

	char NpcActivate(TESForm* base, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5)
	{
		return s_originalNpcActivate(base, target, activator, arg3, arg4, arg5);
	}

	char ActivatorActivate(TESForm* base, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5)
	{
		return s_originalActivatorActivate
			? s_originalActivatorActivate(base, target, activator, arg3, arg4, arg5) : 0;
	}

	bhkCharacterController* Move(Actor* actor, float dt, NiVector3* delta, UInt32 flags)
	{
		return s_originalCreatureMove(actor, dt, delta, flags);
	}

	NiAVObject* Load3D(Actor* actor, bool backgroundLoad)
	{
		return s_originalCreatureLoad3D(actor, backgroundLoad);
	}

	void InstallActivation(const ActivationHooks& hooks)
	{
		//all four base-form activation slots take five stack args and return al (ret 0x14)
		s_activateHook = hooks.creature;
		s_originalCreatureActivate = (CreatureActivateFn)*(UInt32*)kAddr_CreatureActivateSlot;
		SafeWrite32(kAddr_CreatureActivateSlot, (UInt32)hooks.creature);
		s_originalContainerActivate = (CreatureActivateFn)*(UInt32*)kAddr_ContainerActivateSlot;
		SafeWrite32(kAddr_ContainerActivateSlot, (UInt32)hooks.container);
		Log("onebody container activation installed (chained %08X)",
			(UInt32)s_originalContainerActivate);
		s_originalNpcActivate = (CreatureActivateFn)*(UInt32*)kAddr_NpcActivateSlot;
		SafeWrite32(kAddr_NpcActivateSlot, (UInt32)hooks.npc);
		Log("rob npc activation installed (chained %08X)", (UInt32)s_originalNpcActivate);
	}

	void InstallRuntime(const RuntimeHooks& hooks)
	{
		s_moveHook = hooks.move;
		s_load3DHook = hooks.load3D;
		s_originalActivatorActivate =
			(CreatureActivateFn)*(UInt32*)kAddr_ActivatorActivateSlot;
		if (s_originalActivatorActivate
			&& s_originalActivatorActivate != (CreatureActivateFn)hooks.activator) {
			SafeWrite32(kAddr_ActivatorActivateSlot, (UInt32)hooks.activator);
			Log("tether activator installed (chained %08X)",
				(UInt32)s_originalActivatorActivate);
		}
		else Log("tether activator slot invalid, skipped");
		s_originalCreatureActivateBackup = s_originalCreatureActivate;
		s_canaryPre = 0xC0FFEE01;
		s_canaryPost = 0xC0FFEE02;
		//actor move: ret 0x0c and controller result; load3d: ret 4 and node result
		s_originalCreatureMove = (ActorMoveFn)*(UInt32*)kAddr_CreatureMoveSlot;
		SafeWrite32(kAddr_CreatureMoveSlot, (UInt32)hooks.move);
		s_originalCreatureLoad3D = (ActorLoad3DFn)*(UInt32*)kAddr_CreatureLoad3DSlot;
		SafeWrite32(kAddr_CreatureLoad3DSlot, (UInt32)hooks.load3D);
		s_originalCreatureGetAnimation =
			(ActorGetAnimationFn)*(UInt32*)kAddr_CreatureGetAnimationSlot;
		if (s_originalCreatureGetAnimation
			&& s_originalCreatureGetAnimation
				!= (ActorGetAnimationFn)CreatureGetAnimationHook) {
			SafeWrite32(kAddr_CreatureGetAnimationSlot,
				(UInt32)CreatureGetAnimationHook);
			Log("vehicle animdata low-pointer guard 1 installed (chained %08X)",
				(UInt32)s_originalCreatureGetAnimation);
		}
		else Log("vehicle animdata guard slot invalid, skipped");
		s_mainThreadId = GetCurrentThreadId();
		s_originalCreatureMagicTarget = (CreatureMagicTargetFn)*(UInt32*)kAddr_CreatureMagicTargetSlot;
		if (s_originalCreatureMagicTarget
			&& s_originalCreatureMagicTarget != (CreatureMagicTargetFn)CreatureMagicTargetHook) {
			SafeWrite32(kAddr_CreatureMagicTargetSlot, (UInt32)CreatureMagicTargetHook);
			Log("vehicle status immunity installed (chained %08X)", (UInt32)s_originalCreatureMagicTarget);
		}
		else Log("vehicle status immunity slot invalid, skipped");
		if (*(UInt8*)kAddr_VATSLoSCallSite == 0xE8) {
			//native 0x88b880 is thiscall with five stack args, bool result, ret 0x14
			//publish the healable original before the patch; calldetour publishes first
			s_originalVATSLoS = (VATSLoSFn)(kAddr_VATSLoSCallSite + 5 + *(UInt32*)(kAddr_VATSLoSCallSite + 1));
			WriteRelCall(kAddr_VATSLoSCallSite, (UInt32)VATSLoSHook);
			Log("vats hook installed (chained %08X)", (UInt32)s_originalVATSLoS);
		}
		else Log("vats site not a call, skipped (another plugin owns it)");
	}

	void FinishInstall(UInt32 vehicleForms)
	{
		s_hookBackups[0] = (UInt32)s_originalCreatureActivate;
		s_hookBackups[1] = (UInt32)s_originalCreatureMove;
		s_hookBackups[2] = (UInt32)s_originalCreatureMagicTarget;
		s_hookBackups[3] = (UInt32)s_originalVATSLoS;
		Log("init done, %u vehicle forms, hooks installed (creature activate chained %08X, move chained %08X)",
			vehicleForms, (UInt32)s_originalCreatureActivate, (UInt32)s_originalCreatureMove);
	}
}
