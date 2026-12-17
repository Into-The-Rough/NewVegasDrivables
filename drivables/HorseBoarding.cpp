#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "HorseBoarding.h"
#include "HorseFalls.h"
#include "HorseMount.h"
#include "HorseTethers.h"
#include "RideTransitionAccess.h"
#include "dynamics/HavokBody.h"
#include "ActorAnimationApi.h"
#include "ExitClearance.h"
#include "LivingMount.h"
#include "RideControls.h"
#include "RideContinuation.h"
#include "Log.h"
#include <cmath>

namespace Drivables::HorseBoarding {
	static unsigned s_horse;
	static unsigned s_revision;
	static Move s_move;
	static float s_wait;
	static float s_clipTime;
	static float s_phase;
	static float s_phaseAge;
	constexpr float kStandingSpeed = .5f;
	constexpr float kStopTimeout = 4.f;
	constexpr float kLateReleaseSeconds = .10f;

	Move Current(unsigned id)
	{
		return id && id == s_horse ? s_move : Move::Ordinary;
	}

	static void Select(unsigned id, Move move)
	{
		++s_revision;
		s_horse = id;
		s_move = move;
	}

	void Reset()
	{
		Select(0, Move::Ordinary);
		s_wait = s_clipTime = s_phaseAge = 0;
		s_phase = -1;
	}

	static void Offset(NiVector3& point, float yaw, float side, float forward)
	{
		point.x += std::cos(yaw) * side + std::sin(yaw) * forward;
		point.y += -std::sin(yaw) * side + std::cos(yaw) * forward;
	}

	void ExitPoint(Move move, bool right, float yaw, NiVector3& feet)
	{
		if (move == Move::Quick) Offset(feet, yaw, right ? 23.016f : -23.016f, -8.844f);
		else if (move == Move::Jog) Offset(feet, yaw, right ? 11.3f : -11.3f, -14.6f);
	}

	static auto GroundMotion(Actor* actor)
	{
		return HorseFalls::Read(actor, reinterpret_cast<bhkCharacterController*>(GetCharCtrl(actor)));
	}

	bool Shoulder(PlayerCharacter* player, TESObjectREFR* horse, bool right, const NiVector3& ordinary, float yaw)
	{
		if (!player || !horse || !horse->IsActor() || !player->actorMover || !player->baseProcess) return false;
		if (player->baseProcess->IsWeaponOut() || player->baseProcess->GetWantsWeaponOut()) {
			Log("horse boarding: ordinary, holstering");
			return false;
		}
		auto flags = player->actorMover->GetMovementFlags();
		constexpr unsigned unsafe = ActorMover::kMoveFlag_Sneaking | ActorMover::kMoveFlag_Swimming
			| ActorMover::kMoveFlag_Jump | ActorMover::kMoveFlag_Fall | ActorMover::kMoveFlag_Flying;
		if (!(flags & ActorMover::kMoveFlag_Forward) || (flags & unsafe)) {
			Log("horse boarding: ordinary, movement flags %08X", flags);
			return false;
		}
		bool running = (flags & ActorMover::kMoveFlag_Running) != 0;
		float heading = player->rotation.z - yaw;
		float alignment = std::cos(heading);
		float side = 0, forward = 0, reach = 32.f, height = 36.f, lane = 60.f, laneYaw = yaw;
		Move move;
		const char* take;
		if (running && std::fabs(alignment) >= .72f) {
			bool alongside = alignment > 0;
			move = alongside ? Move::Alongside : Move::Shoulder;
			take = alongside ? "running flank" : "front shoulder";
			side = alongside ? 9.f : -1.f;
			forward = alongside ? -42.4f : 76.5f;
		} else if (player->IsThirdPerson() && running && std::sin(heading) * (right ? -1.f : 1.f) >= .8f) {
			move = Move::Hop;
			take = "side hop";
			side = -.021f;
			forward = .042f;
			reach = 22.f;
			height = 14.f;
			lane = 38.f;
			laneYaw += right ? -1.57079633f : 1.57079633f;
		} else if (player->IsThirdPerson() && !running && (flags & ActorMover::kMoveFlag_Walking) && alignment >= .84f) {
			move = Move::Walk;
			take = "walking flank";
			side = 9.013f;
			forward = -110.578f;
			reach = 22.f;
			height = 14.f;
			lane = 110.5f;
		} else {
			Log("horse boarding: ordinary, flags %08X third %u side %s heading %.0f deg", flags,
				player->IsThirdPerson() ? 1u : 0u, right ? "right" : "left", heading * 57.29578f);
			return false;
		}
		NiVector3 start = ordinary;
		Offset(start, yaw, right ? side : -side, forward);
		float dx = start.x - player->position.x, dy = start.y - player->position.y;
		float dz = start.z - player->position.z;
		if (!(dx * dx + dy * dy <= reach * reach && std::fabs(dz) <= height)) {
			Log("horse boarding: ordinary, %s start gap %.1f/%.1f limit %.1f/%.1f", take, std::hypot(dx, dy), dz, reach, height);
			return false;
		}
		unsigned id = horse->refID;
		if (!HorseMount::VariantAvailable(id, move, right)) {
			Log("horse boarding: ordinary, %s clip unavailable", take);
			return false;
		}
		auto* mount = static_cast<Actor*>(horse);
		if (move == Move::Walk || move == Move::Hop) {
			auto rider = GroundMotion(player);
			auto animal = GroundMotion(mount);
			if (!rider.valid || rider.state != hkpCharacterState::kState_OnGround
				|| !animal.valid || animal.state != hkpCharacterState::kState_OnGround
				|| std::hypot(animal.velocity.x, animal.velocity.y) > .40f) {
				Log("horse boarding: ordinary, %s support rider %u/%u horse %u/%u speed %.2f", take,
					unsigned(rider.valid), unsigned(rider.state), unsigned(animal.valid), unsigned(animal.state),
					std::hypot(animal.velocity.x, animal.velocity.y));
				return false;
			}
			float toward = rider.velocity.x * std::sin(laneYaw) + rider.velocity.y * std::cos(laneYaw);
			if (!(toward >= (move == Move::Hop ? 1.35f : .25f))) {
				Log("horse boarding: ordinary, %s approach speed %.2f", take, toward);
				return false;
			}
		}
		auto token = RideContinuation::Capture(mount);
		unsigned revision = s_revision;
		bool clear = ExitClearance::HorseLane(horse, start, laneYaw, lane);
		if (!RideContinuation::Current(token) || revision != s_revision) return false;
		if (!clear) {
			Log("horse boarding: ordinary, %s lane obstructed", take);
			return false;
		}
		Select(id, move);
		Log("horse boarding: %08X %s %s approach %.1f", id, take, right ? "right" : "left", std::sqrt(dx * dx + dy * dy));
		return true;
	}

	static bool ExitLane(Actor* horse, bool right, NiVector3 feet, float yaw)
	{
		ExitPoint(Move::Jog, right, yaw, feet);
		return ExitClearance::HorseLane(horse, feet, yaw, kPlantSpeed * kJogSeconds + 46.f);
	}

	static Move PlanExit(Actor* horse, bool right, const NiVector3& ordinary, float yaw, float speed)
	{
		if (speed > kStandingSpeed) {
			if (speed < 52.f || !RideControls::Held(RideControls::Action::MoveForward) || !HorseMount::VariantAvailable(horse->refID, Move::Jog, right)
				|| !ExitLane(horse, right, ordinary, yaw)) return Move::Ordinary;
			return speed > kPlantSpeed + 5.f ? Move::Checking : Move::Jog;
		}
		auto* player = PlayerCharacter::GetSingleton();
		if (!player || !player->IsThirdPerson() || !RideControls::Held(RideControls::Action::Boost)
			|| !HorseMount::VariantAvailable(horse->refID, Move::Quick, right)) return Move::Ordinary;
		auto ground = GroundMotion(horse);
		if (!ground.valid || ground.state != hkpCharacterState::kState_OnGround
			|| std::hypot(ground.velocity.x, ground.velocity.y) > .20f) return Move::Ordinary;
		NiVector3 plant = ordinary;
		ExitPoint(Move::Quick, right, yaw, plant);
		float outward = yaw + (right ? 1.57079633f : -1.57079633f);
		return ExitClearance::HorseLane(horse, plant, outward, 20.f) ? Move::Quick : Move::Ordinary;
	}

	static bool WaitForStand(Actor* horse, float speed, float dt)
	{
		if (std::fabs(speed) <= kStandingSpeed && !HorseMount::ActionActive()) {
			auto ground = GroundMotion(horse);
			if (ground.valid && ground.state == hkpCharacterState::kState_OnGround
				&& std::hypot(ground.velocity.x, ground.velocity.y) <= .20f) return false;
		}
		s_wait += dt;
		if (s_wait < kStopTimeout) return true;
		Select(horse->refID, Move::Cancelled);
		Log("horse boarding: %08X standing exit cancelled without a grounded stop, speed %.1f", horse->refID, speed);
		return false;
	}

	static bool Wait(Actor* horse, unsigned id, bool right, const NiVector3& ordinary, float yaw, float speed, float dt, bool eligible)
	{
		s_wait += dt;
		if (eligible && RideControls::Held(RideControls::Action::MoveForward) && s_wait < 2.5f && HorseMount::VariantAvailable(id, Move::Jog, right)) {
			if (speed > kPlantSpeed + 5.f) return true;
			if (speed > 25.f) {
				unsigned revision = s_revision;
				auto token = RideContinuation::Capture(horse);
				bool clear = ExitLane(horse, right, ordinary, yaw);
				bool current = RideContinuation::Current(token);
				if (revision != s_revision) return true;
				if (!current) {
					Reset();
					return false;
				}
				if (clear) {
					Select(id, Move::Jog);
					Log("horse boarding: %08X check complete %.2fs speed %.1f", id, s_wait, speed);
					return false;
				}
			}
		}
		Select(id, Move::Ordinary);
		Log("horse boarding: %08X checking to standing exit, speed %.1f", id, speed);
		s_wait = 0;
		return WaitForStand(horse, speed, 0);
	}

	bool CheckDismount(TESObjectREFR* vehicle, bool right, bool starting, float dt)
	{
		Actor* horse = vehicle && vehicle->IsActor() ? static_cast<Actor*>(vehicle) : nullptr;
		unsigned id = horse ? horse->refID : 0;
		if (starting) Reset();
		if (!id || (!starting && s_horse != id)) return false;
		auto controller = reinterpret_cast<bhkCharacterController*>(GetCharCtrl(horse));
		if (controller && controller->chrContext.hkState == hkpCharacterState::kState_Swimming) {
			Reset();
			return false;
		}
		float speed = ExitSpeed(id);
		if (!starting && s_move != Move::Checking) return s_move == Move::Ordinary && WaitForStand(horse, speed, dt);
		unsigned revision = s_revision;
		auto token = RideContinuation::Capture(horse);
		const auto& config = RideTransitionAccess::CurrentConfig();
		float yaw = horse->rotation.z + config.mountRiderYaw * .0174532925f;
		NiVector3 feet{};
		float facing = 0;
		bool eligible = speed >= 0 && controller && controller->chrContext.hkState == hkpCharacterState::kState_OnGround
			&& !HorseTethers::HasPending() && !HorseMount::ActionActive() && HorseMount::MountGroundPoint(horse, config, right, feet, facing);
		if (revision != s_revision) return true;
		if (!RideContinuation::Current(token)) {
			Reset();
			return false;
		}
		if (!starting) return Wait(horse, id, right, feet, yaw, speed, dt, eligible);
		Move move = eligible ? PlanExit(horse, right, feet, yaw, speed) : Move::Ordinary;
		if (revision != s_revision) return true;
		if (!RideContinuation::Current(token)) return false;
		Select(id, move);
		const char* name = move == Move::Ordinary ? "standing" : move == Move::Quick ? "quick"
			: move == Move::Checking                                                 ? "checking"
																					 : "jog";
		Log("horse boarding: %08X %s exit %s speed %.1f", id, name, right ? "right" : "left", speed);
		return move == Move::Checking || (move == Move::Ordinary && WaitForStand(horse, speed, 0));
	}

	ClipEnd AdvanceExit(unsigned id, float phase, float duration, float dt, float& cameraPhase)
	{
		auto move = Current(id);
		//jog has one planted foot at 89%, quick has both at 97%, ordinary lands its trailing foot at 99%
		float plant = move == Move::Jog ? .89f : move == Move::Quick ? .97f
																	 : .99f;
		s_clipTime += dt;
		s_phaseAge = phase > s_phase ? 0.f : s_phaseAge + dt;
		if (phase >= 0 && phase <= 1) {
			s_phase = std::fmax(s_phase, phase);
			cameraPhase = std::fmax(cameraPhase, std::fmin(s_phase / plant, 1.f));
			if (s_phase >= plant) return ClipEnd::Landed;
		} else if (s_phase >= plant - std::fmin(dt / duration, .025f)) {
			return ClipEnd::Landed;
		}
		if (move == Move::Ordinary && s_phase >= 0 && (plant - s_phase) * duration <= kLateReleaseSeconds
			&& (phase < 0 || s_phaseAge >= kLateReleaseSeconds)) {
			Log("horse boarding: %08X standing exit released at native fade %.3f", id, s_phase);
			return ClipEnd::Landed;
		}
		bool neverStarted = s_phase <= 0 && s_clipTime >= kExitClockGrace;
		bool cancelledJog = move == Move::Jog && s_phase <= 0 && !RideControls::Held(RideControls::Action::MoveForward);
		if (!cancelledJog && !neverStarted && s_clipTime < duration + kExitClockGrace) return ClipEnd::Playing;
		Log("horse boarding: %08X exit clock stalled at %.3f after %.2fs", id, s_phase, s_clipTime);
		if (cancelledJog || (neverStarted && AuthoredExit(move))) {
			Reset();
			Select(id, Move::Ordinary);
			return ClipEnd::Ordinary;
		}
		return ClipEnd::Landed;
	}

	void Drive(unsigned id, int step, LivingMount::Input& command, bool exiting)
	{
		if (!id || s_horse != id) return;
		if (exiting) {
			command = {};
			if (s_move == Move::Jog) {
				command.forward = 1;
				command.cap = kPlantSpeed;
			} else {
				command.brake = 1;
			}
			return;
		}
		switch (s_move) {
			case Move::Walk:
			case Move::Hop:
				if (step < 0) break;
				command = {};
				command.brake = 1;
				break;
			case Move::Alongside:
			case Move::Shoulder:
				if (step < 0) break;
				command = {};
				if (!step) break;
				command.forward = 1;
				command.cap = kPlantSpeed;
				break;
			default:
				break;
		}
	}

	NiVector3 ReleaseVelocity(Actor* horse)
	{
		if (!horse || Current(horse->refID) != Move::Jog || !RideControls::Held(RideControls::Action::MoveForward)) return {};
		auto sample = HorseFalls::Read(horse, reinterpret_cast<bhkCharacterController*>(GetCharCtrl(horse)));
		if (!sample.valid || sample.state != hkpCharacterState::kState_OnGround) return {};
		float speed = std::hypot(sample.velocity.x, sample.velocity.y);
		if (!(speed > 0)) return {};
		float scale = std::fmin(1.f, kPlantSpeed / (HavokBody::kMetresToGame * speed)) * sample.velocityUnits;
		return {sample.velocity.x * scale, sample.velocity.y * scale, 0.f};
	}
}
