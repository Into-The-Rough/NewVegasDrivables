#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "MountTemperament.h"
#include "HorseOwnership.h"
#include "HorseReactions.h"
#include "LivingMount.h"
#include "Log.h"
#include <cmath>

namespace Drivables::MountTemperament
{
	void Reset(State& state)
	{
		state.seconds = 0;
		state.away = 0;
		state.cooldown = 0;
		state.rear = false;
		state.healthSeen = -1;
	}

	void Soothe(State& state)
	{
		if (state.seconds <= 0) return;
		state.seconds *= .45f;
		state.riderControl += (1.f - state.riderControl) * .6f;
		state.rear = false;
	}

	void Frighten(State& state, Actor* mount, const NiVector3* source,
		float strength, const char* why, const Ride& ride)
	{
		if (!mount || !ride.driving || !ride.livingMount || !ride.spooks) return;
		int side = 0;
		if (source) {
			float dx = source->x - mount->position.x;
			float dy = source->y - mount->position.y;
			float distanceSquared = dx * dx + dy * dy;
			float lateral = dx * std::cos(ride.heading) - dy * std::sin(ride.heading);
			if (distanceSquared > 1.f && lateral * lateral > .10f * distanceSquared)
				side = lateral > 0 ? 1 : -1;
		}
		HorseReactions::Frighten(mount->refID, strength, side);
		if (state.cooldown > 0) return;
		auto fright = HorseExperiencePolicy::Panic(HorseOwnership::Experience(mount->refID), strength);
		if (fright.seconds <= 0) return;
		float away = ride.heading;
		if (source) {
			float dx = mount->position.x - source->x, dy = mount->position.y - source->y;
			if (dx * dx + dy * dy > 1.0f) away = atan2f(dx, dy);
		}
		state.seconds = fright.seconds;
		state.riderControl = fright.riderControl;
		state.away = away;
		state.rear = fright.rear;
		state.cooldown = state.seconds + 5.0f;
		Log("mount: %08X frightened (%s %.2f), bolts %.1fs toward %.2f%s", mount->refID, why,
			strength, state.seconds, away, state.rear ? " after a rear" : "");
	}

	void PollHealth(State& state, Actor* mount, PlayerCharacter* rider, const Ride& ride, float dt)
	{
		if (state.cooldown > 0) state.cooldown -= dt;
		float mountHealth = mount->avOwner.GetActorValue(kAVCode_Health);
		if (state.healthSeen >= 0 && mountHealth < state.healthSeen - 0.5f) {
			//player's native combat target getter reads its current reticle actor
			Actor* foe = rider ? rider->GetCombatTarget() : nullptr;
			Frighten(state, mount, foe && foe != mount ? &foe->position : nullptr,
				(state.healthSeen - mountHealth) / 60.0f, "hurt", ride);
		}
		state.healthSeen = mountHealth;
	}

	bool TakeRear(State& state, bool actionLocked, bool onGround, bool jumping, float speed)
	{
		bool rear = state.rear && !actionLocked && onGround && !jumping && std::fabs(speed) <= 0.5f;
		if (state.rear && (rear || actionLocked || std::fabs(speed) > 0.5f)) state.rear = false;
		return rear;
	}

	void ApplyBolt(State& state, LivingMount::Input& command, float heading, float steer,
		bool allowed, float dt)
	{
		if (state.seconds > 0 && allowed) {
			state.seconds -= dt;
			float dyaw = LivingMount::WrapAngle(state.away - heading) * 1.5f;
			if (dyaw > 1.0f) dyaw = 1.0f; else if (dyaw < -1.0f) dyaw = -1.0f;
			command = { 1.0f, 0, 0, dyaw * (1.0f - state.riderControl)
				+ steer * state.riderControl, true, false };
		}
	}
}
