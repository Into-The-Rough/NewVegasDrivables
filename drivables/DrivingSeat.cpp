#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "DrivingSeat.h"
#include "Config.h"
#include "RiderPositionApi.h"
#include "MountProxyPair.h"
#include "SteadyFrame.h"
#include <cmath>

namespace Drivables::DrivingSeat
{
	static bool Beyond(const NiVector3& a, const NiVector3& b)
	{
		float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
		return x * x + y * y + z * z > kRiderReach * kRiderReach;
	}

	Placement Place(State& state, PlayerCharacter* player, TESObjectREFR* vehicle,
		const Config& config, const Frame& frame)
	{
		//bicycles use is3rdPerson +0x64a; the car transition tests byte +0x64c
		bool firstPerson = config.bicycle ? !player->IsThirdPerson() : *((UInt8*)player + 0x64C) == 0;
		float seatFwd = firstPerson ? config.seat1stFwd : config.seatFwdOffset;
		if (frame.lookBack && !firstPerson) seatFwd = -seatFwd;
		float seatZ = firstPerson ? config.seat1stZ : config.seatZOffset;
		state.lift = 0;
		//the capsule stays above the hull; the camera shoulder offsets repay this lift
		if (frame.physicsActive() && !firstPerson && seatZ < 380.0f) {
			state.lift = 380.0f - seatZ;
			seatZ = 380.0f;
		}
		NiVector3 seat = vehicle->position;
		seat.x += sinf(frame.heading) * seatFwd;
		seat.y += cosf(frame.heading) * seatFwd;
		seat.z += seatZ;
		state.cameraOffset = {};
		NiVector3 exposedSeat;
		state.bodySeat = (ExposedRiderPosition(player, vehicle, exposedSeat)
							 || (frame.cabSeat && SealedRiderPosition(vehicle, exposedSeat)))
			&& MountProxyPair::BindVehicle(player, vehicle, frame.hullID);
		if (state.bodySeat) {
			state.cameraOffset = { seat.x - exposedSeat.x, seat.y - exposedSeat.y, seat.z - exposedSeat.z };
			//the camera repays the seat's height over the deck, not the steadied rider's give
			state.lift = exposedSeat.z - vehicle->position.z - config.seatZOffset - SteadyFrame::RiderLift();
			seat = exposedSeat;
		}
		bool riderMoved = state.hasSeated && Beyond(player->position, state.seated)
			&& Beyond(player->position, seat);
		if (!riderMoved) {
			state.seated = seat;
			state.hasSeated = true;
		}
		return { seat, firstPerson, riderMoved };
	}
}
