#pragma once

class TESForm;
class TESObjectREFR;
class Actor;
class NiAVObject;
class bhkCharacterController;
struct NiVector3;

namespace Drivables::VehicleHooks
{
	typedef char (__fastcall* ActivationHook)(TESForm*, void*, TESObjectREFR*, TESObjectREFR*, UInt8, TESForm*, UInt32);
	typedef bhkCharacterController* (__fastcall* MoveHook)(Actor*, void*, float, NiVector3*, UInt32);
	typedef NiAVObject* (__fastcall* Load3DHook)(Actor*, void*, bool);

	struct ActivationHooks
	{
		ActivationHook creature;
		ActivationHook container;
		ActivationHook npc;
	};

	struct RuntimeHooks
	{
		ActivationHook activator;
		MoveHook move;
		Load3DHook load3D;
	};

	void InstallActivation(const ActivationHooks& hooks);
	void InstallRuntime(const RuntimeHooks& hooks);
	void FinishInstall(UInt32 vehicleForms);
	void Observe(const char* when);
	void DrainAnimationGuard(UInt32 frame);
	void CheckIntegrity();

	char Activate(TESForm* base, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5);
	char ContainerActivate(TESForm* base, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5);
	char NpcActivate(TESForm* base, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5);
	char ActivatorActivate(TESForm* base, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5);
	bhkCharacterController* Move(Actor* actor, float dt, NiVector3* delta, UInt32 flags);
	NiAVObject* Load3D(Actor* actor, bool backgroundLoad);
}
