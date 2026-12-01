#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/RideExit.h"
#include "drivables/Boarding.h"
#include "drivables/CarAnim.h"
#include "drivables/CycleAnim.h"
#include "drivables/DriverTransitionApi.h"
#include "drivables/PassengerDoors.h"
#include "drivables/RideContinuation.h"
#include "drivables/RideTransitionInternal.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/VehicleRefApi.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::RideExit {
	unsigned Aboard() { return SeatOccupancy::CrewCount(s_vehRefID); }

	bool PassengerOut(RideStop::Plan& plan, float speed)
	{
		const UInt32 vehicle = s_vehRefID;
		for (UInt32 seat = 1; seat <= kPassengerCapacity; ++seat) {
			UInt32 actor = SeatOccupancy::Crew(vehicle, seat);
			if (!actor) continue;
			const UInt8 door = PassengerDoors::SeatDoor(vehicle, seat);
			bool shut = false;
			for (unsigned side = 0; side < RideStop::kDoorSides; ++side)
				shut |= (door >> side & 1) && !RideStop::CrewDoorSwinging(plan, side);
			if (!RideStop::CrewDoorsOpen(plan, door)) {
				if (shut) Log("exit: %08X passenger %08X seat %u opens door mask %u %.2f s into the stop", vehicle, actor, seat, door, plan.seconds);
				return false;
			}
			Log("exit: %08X passenger %08X seat %u gets out %.2f s into the stop at %.1f m/s, %.2f s after the first, %u aboard",
				vehicle, actor, seat, plan.seconds, speed, plan.crewClock, SeatOccupancy::CrewCount(vehicle));
			return SeatOccupancy::ReleaseSeat(vehicle, seat,
				plan.reason == RideStop::Reason::Urgent ? "bails out of its stopping ride" : "gets out of its stopped ride");
		}
		return false;
	}

	//why the rider cannot play an exit clip, null when it can
	static const char* Refusal(TESObjectREFR* vehicle, Actor* rider)
	{
		if (!rider) return "no rider to animate";
		if (!vehicle) return "its vehicle is gone";
		if (!rider->GetRefNiNode()) return "the rider has no 3d";
		if (CycleAnim::Active(s_cycleAnim)) return nullptr;
		if (!CarAnim::Active(s_carAnim)) return "no driver pack on this ride";
		if (!CarAnim::TransitionAvailable(s_carAnim)) return "its driver pack has no get-out clip";
		if (!RideTransition::DriverClipAvailable(vehicle)) return "its driver's door is missing";
		return nullptr;
	}

	float BeginDriverClip(const RideStop::Plan& plan)
	{
		TESObjectREFR* vehicle = ResolveVehicleRef(s_vehRefID);
		Actor* rider = s_aiNpc.Resolve();
		const UInt32 riderID = s_aiNpc.RefID(), vehicleID = s_vehRefID;
		if (const char* refusal = Refusal(vehicle, rider)) {
			Log("exit: %08X rider %08X steps out at once, %s", vehicleID, riderID, refusal);
			return 0;
		}
		const bool cycle = CycleAnim::Active(s_cycleAnim);
		const float rate = RideStop::ClipRate(plan.reason);
		auto continuation = RideContinuation::Capture(rider);
		float seconds = BeginSeatedRiderDismount(rider, rate);
		if (!RideContinuation::Current(continuation) || s_vehRefID != vehicleID) return 0;
		if (!(seconds > 0)) {
			Log("exit: %08X rider %08X steps out at once, its %s pack refused the clip", vehicleID, riderID,
				cycle ? "cycle" : "driver");
			return 0;
		}
		vehicle = ResolveVehicleRef(vehicleID);
		NiVector3 seat;
		if (vehicle && ResolveDriverBodySeat(vehicle, seat)) Boarding::SeatChange(vehicle, seat, true);
		UInt8 doors = cycle || !vehicle ? 0 : RideTransition::PresentDoors(vehicle, RideTransition::DriverDoor(vehicle));
		Log("exit: %08X rider %08X plays %s at %.2fx (%s), door mask %u", vehicleID, riderID,
			cycle ? CycleAnim::DismountClip() : CarAnim::DismountClip(s_carAnim), rate, RideStop::Name(plan.reason), doors);
		return cycle ? CycleAnim::DismountBudget(rate) : CarAnim::TransitionBudget(s_carAnim);
	}

	bool DriverClipPlaying() { return SeatedRiderTransitionActive(); }

	static void PoseDoor(TESObjectREFR* vehicle, UInt8 mask, float open)
	{
		RideTransition::State doors;
		doors.vehicleID = vehicle->refID;
		doors.doorMask = mask;
		RideTransition::ApplyDoorPose(doors, open);
	}

	void PresentDoors()
	{
		RideStop::Plan& plan = s_cur->aiStop;
		const bool clip = s_cur->aiDismountStage == RideStop::kClip && CarAnim::TransitionActive(s_carAnim);
		if (!clip && !RideStop::CrewDoorsSwinging(plan)) return;
		TESObjectREFR* vehicle = ResolveVehicleRef(s_vehRefID);
		if (!vehicle) return;
		const UInt8 driverDoor = RideTransition::DriverDoor(vehicle);
		//a passenger door that is the driver's as well takes the wider of the two
		float shared = -1;
		for (unsigned side = 0; side < RideStop::kDoorSides; ++side) {
			if (!(plan.crewDoorAt[side] >= 0)) continue;
			const UInt8 bit = (UInt8)(1u << side);
			const float open = RideStop::CrewDoorOpen(plan, side);
			if (!RideStop::CrewDoorSwinging(plan, side)) plan.crewDoorAt[side] = -1;
			if (driverDoor & bit) shared = std::fmax(shared, open);
			else PoseDoor(vehicle, bit, open);
		}
		float sampled = NAN;
		if (clip)
			if (Actor* rider = s_aiNpc.Resolve()) sampled = CarAnim::TransitionDoorOpen(s_carAnim, rider);
		const bool driven = std::isfinite(sampled);
		if (shared >= 0) PoseDoor(vehicle, driverDoor, std::fmax(driven ? sampled : plan.doorOpen, shared));
		else if (driven && (sampled > 0 || plan.doorOpen > 0)) PoseDoor(vehicle, driverDoor, sampled);
		if (driven) plan.doorOpen = sampled;
	}

	void CloseDoors()
	{
		RideStop::Plan& plan = s_cur->aiStop;
		UInt8 mask = 0;
		for (unsigned side = 0; side < RideStop::kDoorSides; ++side) {
			if (plan.crewDoorAt[side] >= 0) mask |= (UInt8)(1u << side);
			plan.crewDoorAt[side] = -1;
		}
		const bool driver = plan.doorOpen > 0;
		plan.doorOpen = 0;
		if (!driver && !mask) return;
		TESObjectREFR* vehicle = ResolveVehicleRef(s_vehRefID);
		if (!vehicle) return;
		if (driver) mask |= RideTransition::DriverDoor(vehicle);
		PoseDoor(vehicle, mask, 0);
	}
}
