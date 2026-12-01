#pragma once
class TESObjectREFR;
namespace DrivingDynamics { struct State; }
namespace Drivables { struct Config; struct SuspensionContactFrame; }

namespace Drivables::CarCrushClimb
{
	struct Input { float dt,throttle,brake; UInt32 filter; bool powered=true; float driveImpulse=0; };
	bool Supports(const Config& config);
	float DriveScale(TESObjectREFR* vehicle,const Config& config);
	float LongitudinalSpeed(TESObjectREFR* vehicle);
	bool Contact(TESObjectREFR* vehicle,UInt32 target,const Config& config,const Input& input);
	bool Begin(TESObjectREFR* vehicle,const Config& config,const Input& input);
	bool OwnsResponse(UInt32 crusher,UInt32 target,const NiVector3& point);
	void Step(TESObjectREFR* vehicle,const Config& config,const DrivingDynamics::State& dynamics,
		const SuspensionContactFrame& contacts,const Input& input);
	void Reset();
	//per patch newtons the tyre's climbable face can react, taken once by the next dynamics step
	void TyreClimb(UInt32 vehicle,float (&capacity)[4]);
}
