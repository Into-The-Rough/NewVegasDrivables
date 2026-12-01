#include "nvse/GameAPI.h"
#include "CrowdBehaviour.h"
#include "CrowdSpriteLayout.h"
#include "OrganicHits.h"
#include <cmath>

namespace Drivables::CrowdBehaviour
{
	using CrowdFigures::Role;

	//racers inside kExcitedRange lift a spectator from idle towards cheering
	constexpr float kExcitedRange = 1600.0f, kExcitedEase = 3.0f, kCheerOn = 0.35f, kCheerOff = 0.18f, kCheerRate = 1.6f;
	//the race leader passing inside kBurstRange sets everyone there roaring for kBurstSeconds
	constexpr float kBurstRange = 900.0f, kBurstSeconds = 2.2f;
	//bench sitters rise past kRiseOn and sit back down after kSitDelay seconds below kSitOff
	constexpr float kRiseOn = 0.45f, kSitOff = 0.12f, kSitDelay = 4.0f;
	//a ride faster than kThreatSpeed heading within kThreatWidth of a spectator inside kWarnSeconds
	//makes them run clear, or duck when it is closer than kDuckSeconds
	constexpr float kThreatSpeed = 420.0f, kThreatWidth = 280.0f, kWarnSeconds = 1.3f, kDuckSeconds = 0.45f;
	constexpr float kRunSpeed = 360.0f, kFleeSeconds = 1.3f, kReturnSpeed = 150.0f, kHomeReach = 18.0f;
	constexpr float kDuckHold = 2.0f, kDownHold = 4.0f, kClearDistance = 700.0f;
	//a ride faster than kStrikeSpeed through kStrikeRadius, its origin within kStrikeHeight of the
	//spectator's feet, knocks the spectator down
	constexpr float kStrikeSpeed = 420.0f, kStrikeRadius = 150.0f, kStrikeHeight = 100.0f, kSpectatorMass = 80.0f;
	//a spectator off its spot reads the ground again every kGroundStep it moves
	constexpr float kGroundStep = 8.0f;
	constexpr float kBlendSeconds = 0.25f;

	static float Seconds(unsigned figure, Role role)
	{
		float d = CrowdFigures::Duration(figure, role);
		if (d > 0) return d;
		if (figure >= CrowdSpriteLayout::kFigures || role >= CrowdFigures::RoleCount) return 0;
		if (role == CrowdFigures::SitDown) role = CrowdFigures::Rise;
		return CrowdSpriteLayout::kRuns[figure][role].seconds;
	}
	static bool OneShot(Role role)
	{
		return role == CrowdFigures::Duck || role == CrowdFigures::Rise || role == CrowdFigures::SitDown;
	}
	static void Play(Spectator& s, Role role)
	{
		if (role == s.role) return;
		s.from = s.role;
		s.fromTime = s.time;
		s.role = role;
		//loops start at the spectator's own phase so a crowd never moves in step
		s.time = OneShot(role) ? 0 : s.phase * Seconds(s.figure, role);
		s.blend = 0;
	}
	static bool Finished(const Spectator& s)
	{
		return s.time >= Seconds(s.figure, s.role);
	}
	static float Distance2(float ax, float ay, float bx, float by)
	{
		float dx = ax - bx, dy = ay - by;
		return dx * dx + dy * dy;
	}

	void Start(Spectator& s, bool bench)
	{
		bool sits = CrowdFigures::HasRole(s.figure, CrowdFigures::Sit)
			|| (s.figure < CrowdSpriteLayout::kFigures && CrowdSpriteLayout::kRuns[s.figure][CrowdFigures::Sit].frames);
		s.bench = bench && sits;
		s.sitting = s.bench;
		s.role = s.from = s.sitting ? CrowdFigures::Sit : CrowdFigures::Idle;
		s.time = s.phase * Seconds(s.figure, s.role);
		s.fromTime = s.time;
		s.blend = 1;
		s.state = CrowdState::Watching;
		s.stateTime = 0;
		s.excitement = s.burst = s.calm = 0;
	}

	//the stands and the roadside react to the racers and the leader
	static void Excite(Spectator& s, const CrowdScene& scene, float dt)
	{
		float nearest = kExcitedRange * kExcitedRange;
		for (unsigned r = 0; r < scene.racerCount; r++)
			nearest = fminf(nearest, Distance2(scene.racers[r].x, scene.racers[r].y, s.position.x, s.position.y));
		float target = 1.0f - sqrtf(nearest) / kExcitedRange;
		s.excitement += (target - s.excitement) * (1.0f - expf(-kExcitedEase * dt));
		s.burst = fmaxf(0.0f, s.burst - dt);
		if (scene.leaderValid && s.burst <= 0
			&& Distance2(scene.leader.x, scene.leader.y, s.position.x, s.position.y) < kBurstRange * kBurstRange)
			s.burst = kBurstSeconds;
	}

	static void Watch(Spectator& s, float dt)
	{
		float level = s.burst > 0 ? 1.0f : s.excitement;
		if (s.bench) {
			if (s.role == CrowdFigures::Rise) { if (Finished(s)) Play(s, CrowdFigures::Cheer); return; }
			if (s.role == CrowdFigures::SitDown) { if (Finished(s)) { s.sitting = true; Play(s, CrowdFigures::Sit); } return; }
			if (s.sitting) {
				if (level > kRiseOn) { s.sitting = false; Play(s, CrowdFigures::Rise); }
				return;
			}
			s.calm = level < kSitOff ? s.calm + dt : 0;
			if (s.calm > kSitDelay) { s.calm = 0; Play(s, CrowdFigures::SitDown); return; }
		}
		if (s.role == CrowdFigures::Cheer ? level > kCheerOff : level > kCheerOn) Play(s, CrowdFigures::Cheer);
		else Play(s, CrowdFigures::Idle);
	}

	//a ride closing fast on the spectator's spot
	static bool Threatened(const Spectator& s, const CrowdScene& scene, float& impact)
	{
		if (!scene.vehicle || scene.vehicleSpeed < kThreatSpeed) return false;
		float rx = s.position.x - scene.vehiclePosition.x, ry = s.position.y - scene.vehiclePosition.y;
		float along = rx * scene.vehicleDirection.x + ry * scene.vehicleDirection.y;
		if (along <= 0) return false;
		float lx = rx - along * scene.vehicleDirection.x, ly = ry - along * scene.vehicleDirection.y;
		impact = along / scene.vehicleSpeed;
		return impact < kWarnSeconds && lx * lx + ly * ly < kThreatWidth * kThreatWidth;
	}

	//off its spot a spectator stands on the landscape, raised by its home floor's lift
	static void Follow(Spectator& s, CrowdScene& scene)
	{
		if (!scene.ground || !scene.groundReads
			|| Distance2(s.position.x, s.position.y, s.readX, s.readY) < kGroundStep * kGroundStep)
			return;
		scene.groundReads--;
		float ground = 0;
		if (!scene.ground(s.position.x, s.position.y, ground) || !std::isfinite(ground)) return;
		s.readX = s.position.x;
		s.readY = s.position.y;
		s.position.z = ground + s.lift;
	}

	bool Think(Spectator& s, CrowdScene& scene, float dt)
	{
		Excite(s, scene, dt);
		s.stateTime += dt;
		bool struck = false;
		if (scene.vehicle && scene.vehicleSpeed > kStrikeSpeed && s.state != CrowdState::Down
			&& fabsf(s.position.z - scene.vehiclePosition.z) < kStrikeHeight
			&& Distance2(s.position.x, s.position.y, scene.vehiclePosition.x, scene.vehiclePosition.y) < kStrikeRadius * kStrikeRadius) {
			OrganicHits::Hit(scene.vehicle, kSpectatorMass * s.scale * s.scale * s.scale, scene.vehicleSpeed / 70.0f, s.position);
			s.state = CrowdState::Down;
			s.stateTime = 0;
			s.sitting = false;
			Play(s, CrowdFigures::Duck);
			struck = true;
		}
		float impact = 0;
		switch (s.state) {
		case CrowdState::Watching:
			if (Threatened(s, scene, impact)) {
				s.sitting = false;
				s.stateTime = 0;
				if (impact < kDuckSeconds) {
					s.state = CrowdState::Ducking;
					Play(s, CrowdFigures::Duck);
					break;
				}
				//away from the ride's line, on whichever side the spectator already stands
				float rx = s.position.x - scene.vehiclePosition.x, ry = s.position.y - scene.vehiclePosition.y;
				float side = rx * scene.vehicleDirection.y - ry * scene.vehicleDirection.x >= 0 ? 1.0f : -1.0f;
				s.flee = { scene.vehicleDirection.y * side, -scene.vehicleDirection.x * side, 0 };
				s.heading = atan2f(s.flee.x, s.flee.y);
				s.state = CrowdState::Fleeing;
				Play(s, CrowdFigures::Run);
				break;
			}
			Watch(s, dt);
			break;
		case CrowdState::Fleeing:
			s.position.x += s.flee.x * kRunSpeed * dt;
			s.position.y += s.flee.y * kRunSpeed * dt;
			Follow(s, scene);
			if (s.stateTime > kFleeSeconds) { s.state = CrowdState::Returning; s.stateTime = 0; }
			break;
		case CrowdState::Ducking:
		case CrowdState::Down: {
			float hold = s.state == CrowdState::Down ? kDownHold : kDuckHold;
			bool clear = !scene.vehicle
				|| Distance2(s.position.x, s.position.y, scene.vehiclePosition.x, scene.vehiclePosition.y) > kClearDistance * kClearDistance;
			if (s.stateTime > hold && clear) { s.state = CrowdState::Returning; s.stateTime = 0; }
			break;
		}
		case CrowdState::Returning: {
			float dx = s.home.x - s.position.x, dy = s.home.y - s.position.y, d = sqrtf(dx * dx + dy * dy);
			if (d < kHomeReach) {
				s.position = s.home;
				s.readX = s.home.x;
				s.readY = s.home.y;
				s.heading = s.homeHeading;
				s.state = CrowdState::Watching;
				s.calm = 0;
				//a bench sitter takes the seat again rather than standing about
				if (s.bench) Play(s, CrowdFigures::SitDown);
				else Play(s, CrowdFigures::Idle);
				break;
			}
			Play(s, CrowdFigures::Run);
			s.heading = atan2f(dx, dy);
			float step = fminf(d, kReturnSpeed * dt);
			s.position.x += dx / d * step;
			s.position.y += dy / d * step;
			Follow(s, scene);
			break;
		}
		}
		//the run plays at walking pace on the way back, cheering quickens with excitement
		float rate = s.state == CrowdState::Returning ? 0.45f
			: s.role == CrowdFigures::Cheer ? s.rate * (1.0f + (kCheerRate - 1.0f) * (s.burst > 0 ? 1.0f : s.excitement)) : 1.0f;
		s.time += dt * rate;
		s.fromTime += dt;
		s.blend = fminf(1.0f, s.blend + dt / kBlendSeconds);
		return struck;
	}
}
