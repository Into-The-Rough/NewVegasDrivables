#pragma once

//Procedural tumbling: a rolled vehicle keeps its angular momentum and loses energy to ground
//contact, instead of being sprung toward a scripted attitude. Kept out of DynamicsCore.h so the
//two can be worked on independently.
//
//Rates are degrees per second, angles degrees, lengths game units. The impulse model stays in the
//rate-space idiom DynamicsCore already uses (scalar per-axis response factors) rather than a full
//inertia tensor, so it tunes the same way as AdvanceAirborneAttitude.

#include "DynamicsCore.h"

namespace DrivingDynamics
{
	struct TumbleAttitude
	{
		float pitch = 0;
		float roll = 0;
		float yaw = 0;
		float pitchRate = 0;
		float rollRate = 0;
		float yawRate = 0;
	};

	struct TumbleContact
	{
		bool valid = false;
		float forward = 0;		//contact point in body frame
		float left = 0;
		float up = 0;
		float offsetX = 0;		//same point as a world offset from the body centre
		float offsetY = 0;
		float offsetZ = 0;
		float penetration = 0;	//positive when the point sits below the ground plane
		float normalX = 0;
		float normalY = 0;
		float normalZ = 1.0f;
	};

	struct TumbleContactInput
	{
		float dt = 0;
		float mass = 1500.0f;
		float wheelbase = 3.0f;
		float track = 2.0f;
		float inertiaScale = 1.45f;
		float restitution = 0.28f;
		float friction = 0.55f;
		float penetrationSlop = 0.5f;	//leave the body just touching so resting contact stays latched
		float bounceFloor = 60.0f;		//below this approach speed a contact stops bouncing
		float gravity = 900.0f;			//game units per second squared
		float supportShare = 1.0f;		//1/contacts, so several corners share the weight
		float velX = 0;			//body linear velocity, world
		float velY = 0;
		float velZ = 0;
	};

	struct TumbleResponse
	{
		bool valid = false;
		float pitchRateDelta = 0;
		float rollRateDelta = 0;
		float yawRateDelta = 0;
		float velXDelta = 0;
		float velYDelta = 0;
		float velZDelta = 0;
		float pushOut = 0;		//eject distance along the ground normal
		float normalImpulse = 0;
	};

	//Deepest support-hull point below the ground plane. The plane is the same slope-through-groundZ
	//model SupportHullClearance uses, so both agree on where the ground is.
	//tolerance lets a body that is merely touching still report contact, otherwise a settled
	//vehicle alternates between penetrating and free and never comes to rest
	inline TumbleContact ResolveTumbleContact(const SupportPoint* points, int count,
		const SupportPose& pose, float tolerance = 2.0f)
	{
		TumbleContact result;
		if (!points || count <= 0 || !Finite(pose.scale) || !Finite(pose.worldX)
			|| !Finite(pose.worldY) || !Finite(pose.worldZ) || !Finite(pose.vehicleX)
			|| !Finite(pose.vehicleY) || !Finite(pose.groundZ)
			|| !Finite(pose.groundSlopeX) || !Finite(pose.groundSlopeY))
			return result;
		for (int i = 0; i < 9; i++)
			if (!Finite(pose.rotation[i])) return result;

		float skin = Finite(tolerance) && tolerance > 0 ? tolerance : 0;
		float best = -skin;
		for (int i = 0; i < count; i++) {
			const SupportPoint& point = points[i];
			if (!Finite(point.forward) || !Finite(point.left) || !Finite(point.up))
				continue;
			float ox = pose.scale * (pose.rotation[0] * point.forward
				+ pose.rotation[1] * point.left + pose.rotation[2] * point.up);
			float oy = pose.scale * (pose.rotation[3] * point.forward
				+ pose.rotation[4] * point.left + pose.rotation[5] * point.up);
			float oz = pose.scale * (pose.rotation[6] * point.forward
				+ pose.rotation[7] * point.left + pose.rotation[8] * point.up);
			float x = pose.worldX + ox;
			float y = pose.worldY + oy;
			float z = pose.worldZ + oz;
			float ground = pose.groundZ + pose.groundSlopeX * (x - pose.vehicleX)
				+ pose.groundSlopeY * (y - pose.vehicleY);
			float depth = ground - z;
			if (!Finite(depth) || depth <= best) continue;
			best = depth;
			result.valid = true;
			result.forward = point.forward;
			result.left = point.left;
			result.up = point.up;
			result.offsetX = ox;
			result.offsetY = oy;
			result.offsetZ = oz;
			result.penetration = depth;
		}
		if (!result.valid) return result;

		//plane normal from the slope gradients, pointing up
		float nx = -pose.groundSlopeX, ny = -pose.groundSlopeY, nz = 1.0f;
		float length = std::sqrt(nx * nx + ny * ny + nz * nz);
		if (!Finite(length) || length < 1e-6f) { nx = 0; ny = 0; nz = 1.0f; length = 1.0f; }
		result.normalX = nx / length;
		result.normalY = ny / length;
		result.normalZ = nz / length;
		return result;
	}

	//All hull points touching or below the plane, deepest first. A single contact cannot stop a body
	//rocking or spinning on the spot, so the caller applies these as sequential impulses the way a
	//resting box is held by several corners at once.
	inline int ResolveTumbleContacts(const SupportPoint* points, int count,
		const SupportPose& pose, TumbleContact* out, int maxOut, float tolerance = 2.0f)
	{
		if (!points || !out || maxOut <= 0) return 0;
		int found = 0;
		for (int i = 0; i < count; i++) {
			SupportPoint single = points[i];
			TumbleContact contact = ResolveTumbleContact(&single, 1, pose, tolerance);
			if (!contact.valid) continue;
			int slot = found;
			if (found < maxOut) found++;
			else if (contact.penetration <= out[maxOut - 1].penetration) continue;
			else slot = maxOut - 1;
			while (slot > 0 && out[slot - 1].penetration < contact.penetration) {
				out[slot] = out[slot - 1];
				slot--;
			}
			out[slot] = contact;
		}
		return found;
	}

	//Impulse at the contact point: restitution kills the approach speed, friction opposes the
	//tangential slide. Both feed angular rates through r x impulse, which is what makes a corner
	//strike pitch and yaw the body instead of only rolling it.
	inline TumbleResponse ResolveTumbleResponse(const TumbleAttitude& state,
		const TumbleContact& contact, const TumbleContactInput& input)
	{
		TumbleResponse response;
		if (!contact.valid || !Finite(input.dt) || input.dt <= 0 || !Finite(input.mass)
			|| input.mass <= 0 || !Finite(input.inertiaScale) || !Finite(input.restitution)
			|| !Finite(input.friction) || !Finite(input.velX) || !Finite(input.velY)
			|| !Finite(input.velZ) || !Finite(state.pitchRate) || !Finite(state.rollRate)
			|| !Finite(state.yawRate))
			return response;

		const float kDegToRad = 0.0174532925f;
		//body angular velocity as a world vector: roll about forward, pitch about left, yaw about up
		float wx = state.rollRate * kDegToRad;
		float wy = state.pitchRate * kDegToRad;
		float wz = state.yawRate * kDegToRad;

		float rx = contact.offsetX, ry = contact.offsetY, rz = contact.offsetZ;
		//contact point velocity = linear + omega x r
		float px = input.velX + (wy * rz - wz * ry);
		float py = input.velY + (wz * rx - wx * rz);
		float pz = input.velZ + (wx * ry - wy * rx);

		float nx = contact.normalX, ny = contact.normalY, nz = contact.normalZ;
		float approach = px * nx + py * ny + pz * nz;

		response.valid = true;
		float slop = Finite(input.penetrationSlop) && input.penetrationSlop > 0
			? input.penetrationSlop : 0;
		response.pushOut = contact.penetration > slop ? contact.penetration - slop : 0;
		if (approach >= 0) return response;	//already separating, only eject

		//A real contact stops bouncing below some speed. Keeping restitution all the way down
		//leaves a body hopping on the spot forever, never in contact long enough to settle.
		float floorSpeed = Finite(input.bounceFloor) && input.bounceFloor > 0
			? input.bounceFloor : 0;
		float restitution = -approach < floorSpeed ? 0 : Clamp(input.restitution, 0, 0.9f);
		//radius of gyration stands in for the inertia tensor, so the impulse divides by its square
		float gyration = Clamp(0.5f * (input.wheelbase + input.track) * 35.0f, 40.0f, 400.0f)
			* std::sqrt(Clamp(input.inertiaScale, 0.50f, 3.0f));
		float invInertia = 1.0f / (gyration * gyration);
		//lever the contact has on rotation about the normal
		float cnx = ry * nz - rz * ny;
		float cny = rz * nx - rx * nz;
		float cnz = rx * ny - ry * nx;
		float leverTerm = (cnx * cnx + cny * cny + cnz * cnz) * invInertia;
		if (!Finite(leverTerm) || leverTerm < 0) leverTerm = 0;
		//solve the contact-point restitution constraint, not the body-centre one
		float impulse = -(1.0f + restitution) * approach / (1.0f + leverTerm);
		if (!Finite(impulse) || impulse <= 0) return response;
		response.normalImpulse = impulse;

		//tangential slide at the contact
		float tx = px - approach * nx;
		float ty = py - approach * ny;
		float tz = pz - approach * nz;
		float slide = std::sqrt(tx * tx + ty * ty + tz * tz);
		float friction = Clamp(input.friction, 0, 1.5f);
		float fx = 0, fy = 0, fz = 0;
		if (Finite(slide) && slide > 1e-4f) {
			float limit = friction * impulse;
			float applied = limit < slide ? limit : slide;
			fx = -tx / slide * applied;
			fy = -ty / slide * applied;
			fz = -tz / slide * applied;
		}

		//Sustained support. At rest the approach speed is zero so restitution contributes nothing,
		//and without this a body simply freezes at whatever angle it stopped at instead of falling
		//onto a face. Symmetric contacts cancel, an off-centre one topples.
		float support = 0;
		if (Finite(input.gravity) && input.gravity > 0) {
			float share = Finite(input.supportShare) ? Clamp(input.supportShare, 0, 1.0f) : 1.0f;
			support = input.gravity * input.dt * share / (1.0f + leverTerm);
		}

		float jx = (impulse + support) * nx + fx;
		float jy = (impulse + support) * ny + fy;
		float jz = (impulse + support) * nz + fz;

		response.velXDelta = jx;
		response.velYDelta = jy;
		response.velZDelta = jz;

		//torque = r x j, converted to a rate change by the same inertia proxy
		float torqueX = ry * jz - rz * jy;	//roll
		float torqueY = rz * jx - rx * jz;	//pitch
		float torqueZ = rx * jy - ry * jx;	//yaw
		response.rollRateDelta = torqueX * invInertia / kDegToRad;
		response.pitchRateDelta = torqueY * invInertia / kDegToRad;
		response.yawRateDelta = torqueZ * invInertia / kDegToRad;
		if (!Finite(response.rollRateDelta)) response.rollRateDelta = 0;
		if (!Finite(response.pitchRateDelta)) response.pitchRateDelta = 0;
		if (!Finite(response.yawRateDelta)) response.yawRateDelta = 0;
		return response;
	}

	//Free rotation with light drag. No restoring term and no target, so a tumble runs until contact
	//takes the energy out of it.
	inline bool AdvanceTumble(TumbleAttitude& state, float dt, float drag)
	{
		if (!Finite(dt) || dt <= 0 || !Finite(drag) || !Finite(state.pitch) || !Finite(state.roll)
			|| !Finite(state.yaw) || !Finite(state.pitchRate) || !Finite(state.rollRate)
			|| !Finite(state.yawRate))
			return false;
		float decay = Clamp(drag, 0, 8.0f);
		float remaining = dt > 0.1f ? 0.1f : dt;
		while (remaining > 0) {
			float step = remaining > 1.0f / 120.0f ? 1.0f / 120.0f : remaining;
			float keep = std::exp(-decay * step);
			state.pitchRate *= keep;
			state.rollRate *= keep;
			state.yawRate *= keep;
			state.pitch += state.pitchRate * step;
			state.roll += state.rollRate * step;
			state.yaw += state.yawRate * step;
			remaining -= step;
		}
		if (std::fabs(state.pitch) > 3600.0f) state.pitch = std::fmod(state.pitch, 360.0f);
		if (std::fabs(state.roll) > 3600.0f) state.roll = std::fmod(state.roll, 360.0f);
		if (std::fabs(state.yaw) > 3600.0f) state.yaw = std::fmod(state.yaw, 360.0f);
		return Finite(state.pitch) && Finite(state.roll) && Finite(state.yaw);
	}

	//Gravity settling toward the nearest resting face.
	//
	//Emergent toppling out of an approximate contact solver is chaotic: whether a body balanced on
	//a corner falls the right way depends on details the model does not represent, and no tuning of
	//damping or support strength made it converge. This expresses the same physics directly. A box
	//on a flat surface behaves as a pendulum about its contact edge, with restoring torque
	//proportional to the sine of twice the tilt off the face, vanishing at the face and strongest
	//at the balance point. Measuring the error from the NEAREST face means the push is always
	//toward the closest full contact, and it decays naturally as the body arrives.
	//
	//Yaw has no preferred rest, so it only damps.
	//rateKnee ramps the whole effect in only as the tumble dies, so a fast roll is untouched and
	//keeps its momentum, and gravity takes over once it has slowed to a stop
	//pitchPeriod and rollPeriod are the spacing of the stable resting attitudes on each axis.
	//A vehicle is far longer than it is tall, so nose down and tail down are faces of the bounding
	//box but not places it can rest: pitch settles every 180 degrees, roll every 90.
	inline void TumbleSettleToFace(TumbleAttitude& state, float dt, float strength, float damping,
		float rateKnee, float pitchPeriod = 180.0f, float rollPeriod = 90.0f)
	{
		if (!Finite(pitchPeriod) || pitchPeriod <= 0 || !Finite(rollPeriod) || rollPeriod <= 0)
			return;
		if (!Finite(dt) || dt <= 0 || !Finite(strength) || !Finite(damping) || !Finite(rateKnee)
			|| rateKnee <= 0 || !Finite(state.pitch) || !Finite(state.roll)
			|| !Finite(state.pitchRate) || !Finite(state.rollRate) || !Finite(state.yawRate))
			return;
		float spin = std::sqrt(state.pitchRate * state.pitchRate
			+ state.rollRate * state.rollRate + state.yawRate * state.yawRate);
		if (!Finite(spin)) return;
		float blend = 1.0f - Clamp(spin / rateKnee, 0, 1.0f);
		if (blend <= 0) return;
		strength *= blend;
		damping *= blend;
		const float kDegToRad = 0.0174532925f;
		float remaining = dt > 0.1f ? 0.1f : dt;
		while (remaining > 0) {
			float step = remaining > 1.0f / 120.0f ? 1.0f / 120.0f : remaining;
			//signed offset from the nearest multiple of 90, always within +/-45
			float pitchOff = state.pitch
				- std::floor(state.pitch / pitchPeriod + 0.5f) * pitchPeriod;
			float rollOff = state.roll
				- std::floor(state.roll / rollPeriod + 0.5f) * rollPeriod;
			//sin(2x) is the textbook pendulum profile: zero at a face, zero at the balance point,
			//sign flipping between them. Taken literally a body balanced on end never falls, which
			//is true of a knife edge and false of a vehicle, whose contact patch makes that
			//equilibrium vanishingly narrow. Raising it to a fractional power keeps the zeros and
			//the sign structure but makes the torque decisive everywhere in between.
			float pitchTerm = std::sin(pitchOff * (180.0f / pitchPeriod) * 2.0f * kDegToRad);
			float rollTerm = std::sin(rollOff * (180.0f / rollPeriod) * 2.0f * kDegToRad);
			pitchTerm = pitchTerm < 0 ? -std::pow(-pitchTerm, 0.30f) : std::pow(pitchTerm, 0.30f);
			rollTerm = rollTerm < 0 ? -std::pow(-rollTerm, 0.30f) : std::pow(rollTerm, 0.30f);
			state.pitchRate -= pitchTerm * strength * step;
			state.rollRate -= rollTerm * strength * step;
			float keep = std::exp(-damping * step);
			state.pitchRate *= keep;
			state.rollRate *= keep;
			state.yawRate *= keep;
			state.pitch += state.pitchRate * step;
			state.roll += state.rollRate * step;
			state.yaw += state.yawRate * step;
			remaining -= step;
		}
	}

	//Rotational energy proxy in rate-space, used to decide when a tumble has finished.
	inline float TumbleEnergy(const TumbleAttitude& state)
	{
		if (!Finite(state.pitchRate) || !Finite(state.rollRate) || !Finite(state.yawRate))
			return 0;
		return state.pitchRate * state.pitchRate + state.rollRate * state.rollRate
			+ state.yawRate * state.yawRate;
	}

	//Settled once the body has been slow and in contact continuously for the dwell period. The
	//caller feeds the timer so a single bounce cannot latch it.
	inline bool TumbleSettled(const TumbleAttitude& state, float linearSpeed, float restTimer,
		float dwell, float rateLimit, float speedLimit)
	{
		if (!Finite(linearSpeed) || !Finite(restTimer) || !Finite(dwell)
			|| !Finite(rateLimit) || !Finite(speedLimit))
			return false;
		if (std::fabs(state.pitchRate) > rateLimit) return false;
		if (std::fabs(state.rollRate) > rateLimit) return false;
		if (std::fabs(state.yawRate) > rateLimit) return false;
		if (std::fabs(linearSpeed) > speedLimit) return false;
		return restTimer >= dwell;
	}
}
