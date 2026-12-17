#pragma once
#include "MountedMelee.h"

class Actor;
class PlayerCharacter;
class TESObjectREFR;
class TESIdleForm;
struct AnimData;
namespace Drivables { struct Config; }
namespace Drivables::HorseBoarding {
	enum class Move;
}

namespace HorseMount
{
	bool CanCrap(Actor* horse);
	bool BeginCrapIdle(Actor* horse);
	float CrapProgress(Actor* horse);
	void StopCrapIdle(Actor* horse);
	enum class CareBlock { None, Unsafe, Weapon, FirstPerson };
	struct ReactionRide {
		unsigned rider = 0, gait = 0;
		bool safe = false, still = false, calmSafe = false;
		CareBlock careBlock = CareBlock::Unsafe;
	};
	ReactionRide ReactionState(unsigned horseID);

	struct Signals
	{
		unsigned animationGroup;
		float animationFrequency;
		bool rear;
		bool canRear;
		bool grounded;
		bool airborne;
		bool controllerValid;
		bool jumpTakeoff;
		float pivot;
		float rearSide;		//steer held with the rear chord, the rear becomes a half turn
		bool soloBusy;		//a horse-only clip is playing, no pair may start over it
		float yawRate;
		float turnCapacity;
		bool locomotionRequested = false;
		float turnDeadZone = 0;
		bool manualRear = false, jumpHeld = false, rearJumpSafe = false;
		unsigned swimClip = 0xFF;
		float swimFrequency = 1.0f;
		bool terrainSupported = false;
		bool footwork = false;
		float footworkSide = 0;
	};

	//horse-only clips over the gait, the rider keeps its seat clip
	enum SoloClip : unsigned
	{
		kSoloWalkStart,
		kSoloWalkEndLeft,
		kSoloWalkEndRight,
		kSoloWalkLeft135,
		kSoloWalkRight135,
		kSoloWalkLeft180,
		kSoloWalkRight180,
		kSoloTrotLeft135,
		kSoloTrotRight135,
		kSoloCanterLeft135,
		kSoloCanterRight135,
		kSoloAttackFrontLegs,
		kSoloAttackBackLeg,
		kSoloAttackBackLegs,
		kSoloAttackBackLegRight,
		kSoloSwimIdle,
		kSoloSwimForward,
		kSoloSwimBack,
		kSoloSwimLeft,
		kSoloSwimRight,
		kSoloSwimEnter,
		//the ridden mount's own sMountHornClip, its form is built from the profile path
		kSoloMountHorn,
		//its sMountHornRunClip, played over a moving mount
		kSoloMountHornRun,
		kSoloClipCount
	};

	bool Begin(PlayerCharacter* pc, TESObjectREFR* horse, bool animateMount = true);
	bool UpdateGroundContact(bool grounded, bool airborne, bool jumping, float dt);
	void Update(PlayerCharacter* pc, TESObjectREFR* horse,
		const Signals& signals, float dt);
	bool BeginDeath(PlayerCharacter* pc, TESObjectREFR* horse, bool moving);
	bool UpdateDeath(PlayerCharacter* pc, TESObjectREFR* horse, float dt);
	bool DeathActive();
	void QueueHit(unsigned refID, unsigned sourceRefID);
	void UpdateHits(float dt);
	bool Stumble(PlayerCharacter* player, Actor* horse);
	bool ReleaseJumpForFall(PlayerCharacter* player, Actor* horse);
	void QueueDeath(unsigned refID);
	void UpdateDeaths(float dt);
	bool HoldsDeathRagdoll(unsigned refID);
	void ResetDeaths();
	void End(PlayerCharacter* pc);
	//the camera handoff has shown the player, the mount clip can climb into the seat
	void PlayerRevealed();
	//which side's mount take the next ride plays, a handedness test of the retarget
	void SetMountFromRight(bool right);
	//where the mount clip stands the rider before the climb and where the dismount
	//leaves him, feet on the ground beside the seat, and the way he faces
	bool MountGroundPoint(TESObjectREFR* horse, const Drivables::Config& config, bool fromRight,
		NiVector3& outFeet, float& outYaw);
	//the dismount clip over the seat, returns its length or zero
	float BeginDismountClip();
	float MountClipSeconds(unsigned id);
	bool VariantAvailable(unsigned id, Drivables::HorseBoarding::Move move, bool right);
	int ShoulderStep();
	float ExitClipPhase();
	float DismountClipSeconds();
	bool DismountClipActive();
	bool Active();
	bool IsSeatLoop(TESIdleForm* form);
	bool ActionActive();
	bool ActionCoasts();
	bool JumpActionActive();
	bool RearActionActive();
	float JumpVelocityScale();
	bool CanPairJump();
	bool TakeJumpLaunch();
	bool ApplyVisual(PlayerCharacter* pc);
	bool FacingYaw(float& out);
	bool SeatWorld(NiVector3& out);
	bool FirstPersonCameraPosition(PlayerCharacter* pc, NiVector3& out);
	bool RequestSwing(PlayerCharacter* pc, uint32_t serial, bool left, bool backward);
	Drivables::MountedMelee::PoseStatus ReadSwing(uint32_t serial);
	void ReleaseSwing(uint32_t serial);
	const Drivables::MountedMelee::PoseAdapter& SwingAdapter();
	bool SwingActive();
	bool RequestPat(PlayerCharacter* pc);
	bool PatActive();
	void CancelPat(const char* reason);
	//kSoloMountHorn and kSoloMountHornRun play the profile's clips, every other slot is the horse's own
	bool PlaySoloClip(TESObjectREFR* horse, unsigned clip, const Drivables::Config* profile = nullptr);
	bool SoloClipActive(TESObjectREFR* horse);
	bool StopSoloClip(TESObjectREFR* horse);
	float SoloClipSeconds(unsigned clip, const Drivables::Config* profile = nullptr);
	void HoldSoloClipRate(TESObjectREFR* horse, unsigned clip, float frequency);
	float SoloClipSweepDegrees(unsigned clip);
	const char* SoloClipName(unsigned clip);
	//degrees per second the active paired action spins the horse, rear turns only
	float ActionSweepRate();
	const char* LastActionName();
	bool PivotActive();
	//a kick from a standing turn ends the pivot pair first
	bool ReleasePivot();
	unsigned TetherIdleCount();
	float TetherIdleSeconds(unsigned variation);
	bool PlayTetherIdle(TESObjectREFR* horse, unsigned variation);
	bool TetherIdleActive(TESObjectREFR* horse);
	void StopTetherIdle(TESObjectREFR* horse);
	float FeedIdleSeconds();
	AnimData* WhistleAnimData(PlayerCharacter* player, bool thirdPerson);
	bool BeginWhistleIdle(PlayerCharacter* player, bool thirdPerson);
	bool WhistleIdleOwned(PlayerCharacter* player, bool thirdPerson);
	float WhistleIdleProgress(PlayerCharacter* player, bool thirdPerson);
	void LogWhistleIdle(PlayerCharacter* player, bool thirdPerson, const char* phase, float elapsed);
	void StopWhistleIdle(PlayerCharacter* player, bool thirdPerson);
	bool PlayFeedIdle(TESObjectREFR* horse);
	bool FeedIdleActive(TESObjectREFR* horse);
	void StopFeedIdle(TESObjectREFR* horse);
	void ObserveAutonomousHorse(unsigned refID);
	void UpdateAutonomous(float dt);
	void ForgetAutonomous(unsigned refID);
	void ResetAutonomous();
	void ApplyFallbackVisual(PlayerCharacter* pc);

	bool AiBegin(unsigned index, Actor* rider, TESObjectREFR* horse, bool fromRight);
	bool AiReady(unsigned index, Actor* rider, TESObjectREFR* horse);
	void AiSuspend(unsigned index);
	float AiBeginDismountClip(unsigned index, bool fromRight);
	bool AiMountClipActive(unsigned index);
	bool AiDismountClipActive(unsigned index);
	void AiUpdate(unsigned index, Actor* rider, TESObjectREFR* horse,
		const Signals& signals, float dt);
	bool AiUpdateGroundContact(unsigned index, bool grounded, bool airborne, bool jumping, float dt);
	void AiEnd(unsigned index);
	bool AiEndChecked(unsigned index);
	void AiEndAll();
	bool AiActive(unsigned index);
	//saddle node height above the horse origin, 0 until the seat is resolved
	float SaddleHeight();
	float AiSaddleHeight(unsigned index);
	bool AiActionActive(unsigned index);
	bool AiActionCoasts(unsigned index);
	bool AiJumpActionActive(unsigned index);
	bool AiCanPairJump(unsigned index);
	bool AiTakeJumpLaunch(unsigned index);
	bool AiApplyVisual(unsigned index, Actor* rider);
	bool AiSeatWorld(unsigned index, NiVector3& out);
}
