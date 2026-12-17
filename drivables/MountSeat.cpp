#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "MountSeat.h"
#include "MountProxyPair.h"
#include "HorseMount.h"
#include "Config.h"
#include "Log.h"
#include "../camera/CameraMotionPolicy.h"
#include <cmath>
namespace Drivables
{
	void TeleportActor(Actor* actor, const NiVector3& position);
	void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z);
}
namespace Drivables::MountSeat
{
	//the horse creatures sandbox at their editor location, which for a created ref
	//is where it was created or loaded. once the ride carries the horse far enough
	//for that cell to unload, the missed-package logic warps it home, 3d first and
	//then position. the home rides with the horse instead, so an unridden horse
	//wanders wherever it was left
	void SyncHome(State& state, Actor* mount)
	{
		TESObjectCELL* cell = mount ? mount->parentCell : nullptr;
		if (!cell) return;
		//native SetStartingPosition calls GetHeading(false), which can add the
		//actor's y rotation. the mounted home follows the commanded raw z angle.
		mount->startingPos = mount->position;
		mount->startingZRot = mount->rotation.z;
		mount->startingWorldOrCell = cell->IsInterior() ? (TESForm*)cell : (TESForm*)cell->worldSpace;
		if (cell == state.livingMountCellSeen) return;
		state.livingMountCellSeen = cell;
		Log("mount: %08X home follows into cell %08X", mount->refID, cell->refID);
	}

	//a low seat puts the actor at the saddle, so everything that reads the actor
	//rather than its skeleton, npc aim, melee reach, head tracking, the dialogue
	//camera, finds the rider where he is seen. the high seat parked the capsule
	//above the horse to keep the two apart, the low seat filters it off instead
	constexpr float kLowSeatDrop = 30.0f;

	float Height(const Config& config, bool firstPerson, float saddleHeight)
	{
		if (config.mountLowSeat && saddleHeight > 0) return saddleHeight - kLowSeatDrop;
		return firstPerson ? config.seat1stZ : config.seatZOffset;
	}
	void Resume(State& state, Actor* mount, PlayerCharacter* rider, const Config& config)
	{
		state.resumeHeight = 0;
		state.smoothedSaddleHeight = 0;
		float x = rider->position.x - mount->position.x, y = rider->position.y - mount->position.y;
		float height = rider->position.z - mount->position.z;
		if (config.mountLowSeat && mount->parentCell && mount->parentCell == rider->parentCell
			&& x * x + y * y < 128.f * 128.f && height > 0 && height <= config.seatZOffset)
			state.resumeHeight = height;
		state.firstPersonLift = state.resumeHeight > 0 ? config.seat1stZ - state.resumeHeight : 0;
		Log("mount: saved seat height %.1f, resume height %.1f", height, state.resumeHeight);
	}

	float Place(State& state, Actor* mount, PlayerCharacter* pc, const Config& config,
		float heading, bool firstPerson, float dt)
	{
		float seatForward = firstPerson ? config.seat1stFwd : config.seatFwdOffset;
		float saddle = HorseMount::SaddleHeight();
		//the steady camera rides a saddle height with the stride eased out, the other camera motions sit on the saddle
		if (!CameraMotionPolicy::SteadyChase(config.cameraMotion) || !(saddle > 0) || !std::isfinite(saddle)) state.smoothedSaddleHeight = 0;
		else {
			if (state.smoothedSaddleHeight <= 0 || !std::isfinite(state.smoothedSaddleHeight)
				|| std::fabs(saddle - state.smoothedSaddleHeight) > 40.0f)
				state.smoothedSaddleHeight = saddle;
			else if (dt > 0 && std::isfinite(dt)) {
				float step = dt > 0.1f ? 0.1f : dt;
				state.smoothedSaddleHeight += (saddle - state.smoothedSaddleHeight) * (1.0f - expf(-step * 1.2f));
			}
			saddle = state.smoothedSaddleHeight;
		}
		if (saddle > 0 && std::isfinite(saddle)) state.resumeHeight = 0;
		float seatHeight = config.mountLowSeat && state.resumeHeight > 0 ? state.resumeHeight : Height(config, firstPerson, saddle);
		if (config.mountLowSeat) MountProxyPair::Bind(pc, mount);
		NiVector3 seat = mount->position;
		seat.x += sinf(heading) * seatForward;
		seat.y += cosf(heading) * seatForward;
		seat.z += seatHeight;
		//the rider is the truth, a saddle found far away, a mount two grid cells
		//behind or one without 3d was moved or unloaded under us (a location change
		//restores its persisted position), so the mount comes back under the rider,
		//never the rider to the mount. the engine files the mount's cell as it
		//moves (0x577450), this is the backstop for a move the ride did not make
		float sdx = seat.x - pc->position.x;
		float sdy = seat.y - pc->position.y;
		float sdz = seat.z - pc->position.z;
		float sd2 = sdx * sdx + sdy * sdy + sdz * sdz;
		bool cellsApart = false;
		TESObjectCELL* mountCell = mount->parentCell;
		TESObjectCELL* riderCell = pc->parentCell;
		if (mountCell && riderCell && mountCell != riderCell
			&& !(mountCell->cellFlags & 1) && !(riderCell->cellFlags & 1)
			&& mountCell->exteriorCoords && riderCell->exteriorCoords) {
			int cx = mountCell->exteriorCoords->x - riderCell->exteriorCoords->x;
			int cy = mountCell->exteriorCoords->y - riderCell->exteriorCoords->y;
			cellsApart = cx >= 2 || cx <= -2 || cy >= 2 || cy <= -2;
		}
		//a mount that lost its 3d is pulled back on the first frame without it,
		//the cooldown holds the next pull until the 3d has had time to reload
		if (state.livingMountRehomeCooldown > 0) state.livingMountRehomeCooldown -= dt;
		bool lost3d = !mount->GetRefNiNode() && state.livingMountRehomeCooldown <= 0;
		if (sd2 > 1500.0f * 1500.0f || cellsApart || lost3d) {
			state.livingMountRehomeCooldown = 0.5f;
			Log("mount: %s, rider %.0f/%.0f/%.0f mount %.0f/%.0f/%.0f cells %08X/%08X mount3d %d, pulling the mount under the rider",
				lost3d ? "mount lost its 3d" : cellsApart ? "mount cell two grid cells behind the rider" : "saddle far from the rider",
				pc->position.x, pc->position.y, pc->position.z,
				mount->position.x, mount->position.y, mount->position.z,
				pc->parentCell ? pc->parentCell->refID : 0,
				mount->parentCell ? mount->parentCell->refID : 0,
				mount->GetRefNiNode() ? 1 : 0);
			float ux = -sinf(heading) * seatForward;
			float uy = -cosf(heading) * seatForward;
			if (mount->parentCell == pc->parentCell && mount->GetRefNiNode()) {
				NiVector3 under = pc->position;
				under.x += ux;
				under.y += uy;
				under.z -= seatHeight;
				TeleportActor(mount, under);
			}
			else MoveToRef(mount, pc, ux, uy, -seatHeight);
			seat = mount->position;
			seat.x += sinf(heading) * seatForward;
			seat.y += cosf(heading) * seatForward;
			seat.z += seatHeight;
		}
		state.firstPersonLift = config.mountLowSeat ? config.seat1stZ - seatHeight : 0;
		TeleportActor(pc, seat);
		return seatHeight;
	}
}
