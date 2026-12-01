#pragma once
class Actor;
struct AnimData;
namespace Drivables
{
	UInt8* GetVehicleAnimData(Actor* actor);
	const char* LivingMountSlotText(Actor* mount);
	void RestoreLivingMountAnimRates(AnimData* data);
	UInt32 LivingMountMoveMode(UInt32 group);
	bool SetLivingMountMoveMode(Actor* mount, UInt32 group);
	void ClearLivingMountMoveMode(Actor* mount);
	void StopLivingMountMovement(Actor* mount);
}
namespace Drivables::MountAnimation
{
	struct State
	{
		float livingMountSlotEmptySeconds = 0;	//engine movement slot empty while moving
		UInt8 livingMountDeferredGroup = 0xFF;
		float livingMountDeferredSeconds = 0;
		bool livingMountCarryPending = false;	//a gait switch carried a phase this frame
		float livingMountCarryPhase = 0;
		float livingMountCarryClock = 0;
	};
	bool Play(State& state, Actor* actor, UInt32 groupID);
	bool Present(State& state, Actor* mount, UInt32 groupID);
	struct Frame { UInt32 group; float frequency; };
	struct Presentation
	{
		UInt8 solo, soloHold;
		bool actionLocked, swimming;
		float speed;
		const char* lastOverlay;
		float sinceOverlay;
	};
	Frame Player(State& state, Actor* mount, UInt8& currentGroup, const Frame& desired,
		const Presentation& input, float animationSpeed, float dt);
	Frame Ai(State& state, Actor* mount, UInt8& currentGroup, const Frame& desired, float dt);

}
