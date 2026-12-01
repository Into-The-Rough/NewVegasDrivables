#pragma once

#include "HorseExperiencePolicy.h"
#include "HorseAffinityDisplay.h"
#include "HorseCompanionDisplay.h"

class TESObjectREFR;
struct NVSECommandTableInterface;
struct NVSESerializationInterface;

namespace Drivables::HorseOwnership
{
	enum Command : UInt8
	{
		kCommandFree,
		kCommandFollow,
		kCommandWait,
	};

	struct NameInfo
	{
		UInt32 refID = 0;
		UInt32 baseFormID = 0;
		char baseName[64] = {};
		char customName[32] = {};
		char displayName[64] = {};
	};

	struct StableHorseInfo
	{
		NameInfo name;
		HorseExperiencePolicy::State experience;
		HorseAffinity::Display affinity;
		HorseCompanionDisplay::View companion;
		bool available = false;
		bool stabled = false;
		bool active = false;
		bool dead = false;
		bool ridden = false;
		bool riddenByPlayer = false;
		bool hostile = false;
		bool stolen = false;
		bool requiresTheft = false;
		Command command = kCommandFree;
	};

	enum StableResult : UInt8
	{
		kStableAdded,
		kStableAlreadyRegistered,
		kStableTheftPrompt,
		kStableInvalid,
		kStableDead,
		kStableNotRiding,
		kStableHostile,
		kStableFull,
	};

	void InstallConditionCommands(NVSECommandTableInterface* commands);
	void InitDisplayNameHooks();
	const char* MountPrompt(TESObjectREFR* horse, const char* normalPrompt);
	const char* CustomName(TESObjectREFR* horse);
	const char* DisplayName(TESObjectREFR* horse);
	UInt32 CurrentRiddenHorseRefID();
	bool GetHorseInfo(UInt32 refID, StableHorseInfo& info);
	UInt32 StableHorseCount();
	UInt32 GetStableHorses(StableHorseInfo* entries, UInt32 capacity);
	bool GetCurrentNameInfo(NameInfo& info);
	bool SetCustomName(UInt32 refID, const char* name);
	//a stabled owned horse on its base name that has reached the naming bond stage
	bool AwaitsName(UInt32 refID);
	void ReplaceDefaultName(UInt32 refID, const char* previous, const char* replacement);
	StableResult AddHorseToStable(UInt32 refID);
	bool SetActiveHorse(UInt32 refID);
	bool RemoveHorseFromStable(UInt32 refID);
	bool IsStabled(UInt32 refID);
	bool IsOwned(TESObjectREFR* horse);
	//registered in the stable, stolen or not, or owned by the player
	bool Belongs(TESObjectREFR* horse);
	//the player has this horse: mounted, stabled, tamed or stolen, never deleted as traffic
	bool IsKnown(UInt32 refID);
	//the owner a known stolen horse was taken from, 0 otherwise
	UInt32 StolenFrom(UInt32 refID);
	bool ClaimTamed(UInt32 refID, const HorseExperiencePolicy::State& traits, const char* name);
	bool SetCommand(UInt32 refID, Command command);
	Command GetCommand(UInt32 refID);
	UInt32 FollowingHorseRefID();
	UInt32 ActiveHorseRefID();
	UInt32 LastOwnedHorseRefID();
	bool RequestMount(TESObjectREFR* horse);
	bool RequiresTheftConfirmation(UInt32 refID);
	HorseExperiencePolicy::State Experience(UInt32 refID);
	HorseAffinity::View AffinityView(UInt32 refID);
	bool SetBondForDebug(UInt32 refID, float percent);
	bool ReserveSocial(UInt32 refID, HorseAffinityPolicy::Clock duration);
	HorseAffinityPolicy::Clock AffinityClock();
	void AdvanceAffinityClock(HorseAffinityPolicy::Clock elapsed);
	HorseAffinityPolicy::Change AdvanceAffinityTravel(UInt32 refID, HorseAffinityPolicy::Clock units);
	HorseAffinityPolicy::Change CommitAffinityCare(UInt32 refID, HorseAffinityPolicy::Care kind,
		bool completed, bool restored, UInt32 gain);
	void Update();
	UInt32 TakeApprovedMount();
	void Mounted(TESObjectREFR* horse);
	void OnHorseDeath(UInt32 refID);
	void Forget(UInt32 refID);
	void Save(NVSESerializationInterface* ser);
	bool LoadRecord(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void PrepareLoad();
	void ClearPersistent(bool loadingSave);
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
}
