#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"

namespace Drivables { SInt32 ReferenceItemCount(TESObjectREFR* ref, TESForm* item); }

TESForm* TESObjectREFR::GetBaseForm() const
{
	//the trimmed sdk omits GameObjects.cpp; this is the native caller used by knockdown.
	return ((TESForm* (__thiscall*)(const TESObjectREFR*))0x4181E0)(this);
}

TESWorldSpace* TESObjectREFR::GetParentWorld() const
{
	//unlinked sdk method; native thiscall, no stack args, falls back to the persistent cell
	return ((TESWorldSpace* (__thiscall*)(const TESObjectREFR*))0x575D70)(this);
}

SInt32 TESObjectREFR::GetItemCount(TESForm* form) const
{
	//the trimmed sdk omits this implementation; use the current native/jip condition
	return Drivables::ReferenceItemCount(const_cast<TESObjectREFR*>(this), form);
}

//this project's trimmed sdk does not link GameForms.cpp; keep the sdk API backed by the native lookup.
BGSDestructibleObjectForm* TESForm::GetDestructibleForm() const
{
	return ((BGSDestructibleObjectForm* (__cdecl*)(const TESForm*))0x475400)(this);
}

const char* TESForm::GetModelPath() const
{
	return CdeclCall<const char*>(0x4895B0,this);
}

bool Actor::IsSneaking() const
{
	return actorMover && ((actorMover->GetMovementFlags() & 0xC00) == 0x400);
}

//mirrors the sneak control handler at 0x940E4C, minus its crouch sound
void PlayerCharacter::ToggleSneak(bool toggle)
{
	HighProcess* hiProcess = (HighProcess*)baseProcess;
	if (!hiProcess || hiProcess->processLevel || !actorMover) return;
	PlayerMover* pcMover = (PlayerMover*)actorMover;
	UInt32 movementFlags = pcMover->pcMovementFlags;
	bool isSneaking = (movementFlags & 0x400) != 0;
	if (isSneaking == toggle || lifeState || sitSleepState || (pcControlFlags & 0x40)
		|| hiProcess->knockedState || ((bool*)0x94423D)[hiProcess->currentAction] || GetIsParalyzed())
		return;
	if (toggle) movementFlags |= 0x400;
	else movementFlags &= ~0x400;
	pcMover->ForceMoveMode(movementFlags);
	ThisCall(0x93AB30, this, 0xA + isSneaking);
	if (!isUsingScope) {
		ThisCall(0x8BB650, this, 0, 0, 0);
		ThisCall(0x894CC0, this, 0);
	}
	if (hiProcess->cachedValues) hiProcess->cachedValues->flags &= ~0x3000;
}
