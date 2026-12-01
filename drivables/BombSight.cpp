#include "VehicleProfiles.h"
#include "nvse/GameAPI.h"
#include "Showtime.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "BombSight.h"
#include "Config.h"
#include "DashboardAccess.h"
#include "DrivingWeapons.h"
#include "HavokBodyApi.h"
#include "MissileCamera.h"
#include "PostFx.h"
#include "PlaneGearCollision.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "ThermalView.h"
#include "Log.h"
#include "../dynamics/BombBallistics.h"
#include <cmath>
#include <cstdio>

namespace Drivables
{
	UInt8* HudRootTile();
	UInt8* HudTileChild(UInt8* tile, const char* name);
	void TileString(UInt8* tile, const char* trait, const char* s);
	void TileFloat(UInt8* tile, const char* trait, float v);
	UInt32 SiblingFormID(TESObjectREFR* veh, UInt32 lowID);
}

namespace Drivables::BombSight
{
	constexpr float kEjectSpeed = 300.0f;		//bay push below the airframe, game units/s
	constexpr float kReleaseDrop = 30.0f;		//scaled units under the hull datum
	constexpr float kVelocitySmoothing = 0.12f;	//seconds
	constexpr float kTeleportSpeed = 30000.0f;	//measured jumps above this are warps
	constexpr float kSolveInterval = 0.1f;
	constexpr float kMinDisplayEta = 0.05f;
	constexpr unsigned kSegments = 24;
	constexpr float kHorizon = 60.0f;			//seconds of arc walked at most
	constexpr float kHudHeight = 960.0f;		//virtual ui height, width follows the aspect
	constexpr float kPipHalf = 16.0f;
	constexpr UInt32 kEngineGravity = 0x966A40;		//cdecl double, game units/s2
	constexpr UInt32 kProjectileGravity = 0x966980;	//BGSProjectile thiscall double, the round's multiplier
	constexpr float kTrackSeconds = 90.0f;		//fArrowAgeMax, the engine's own projectile age cap

	static UInt32 s_vehicleID = 0;
	static NiVector3 s_previous = { 0, 0, 0 };
	static BombBallistics::Vec s_velocity;
	static bool s_velocityValid = false;
	static float s_solveTimer = 0;
	static NiVector3 s_impact = { 0, 0, 0 };
	static float s_eta = -1;
	static bool s_shown = false;
	static int s_etaTenths = -2;

	struct Track { UInt32 refID = 0, identity = 0; float age = 0; NiVector3 predicted, last; float predictedEta = 0; };
	static Track s_track;

	static UInt8* SightTile() { return HudTileChild(HudRootTile(), "vehBombSight"); }

	static void Show(bool show)
	{
		if (s_shown == show) return;
		s_shown = show;
		if (UInt8* tile = SightTile()) TileFloat(tile, "visible", show ? 1.0f : 0);
		s_etaTenths = -2;
	}

	static float RoundGravity(TESObjectREFR* vehicle)
	{
		TESForm* form = LookupForm(SharedVehicleForm(VertibirdHardpoints::kNukeWeapon));
		if (!form || form->typeID != kFormType_TESObjectWEAP) return 0;
		BGSProjectile* projectile = ((TESObjectWEAP*)form)->projectile;
		if (!projectile) return 0;
		float engine = (float)((double(__cdecl*)())kEngineGravity)();
		float gravity = (float)ThisCall<double>(kProjectileGravity, projectile) * engine;
		return std::isfinite(gravity) && gravity > 0 ? gravity : 0;
	}

	static void MeasureVelocity(TESObjectREFR* vehicle, float dt)
	{
		const NiVector3& p = vehicle->position;
		if (vehicle->refID != s_vehicleID || !std::isfinite(dt) || dt <= 0) {
			s_vehicleID = vehicle->refID;
			s_previous = p;
			s_velocityValid = false;
			s_velocity = {};
			return;
		}
		BombBallistics::Vec raw = { (p.x - s_previous.x) / dt, (p.y - s_previous.y) / dt, (p.z - s_previous.z) / dt };
		s_previous = p;
		if (!std::isfinite(raw.x) || !std::isfinite(raw.y) || !std::isfinite(raw.z)
			|| BombBallistics::Length(raw) > kTeleportSpeed) {
			s_velocityValid = false;
			return;
		}
		if (!s_velocityValid) { s_velocity = raw; s_velocityValid = true; return; }
		float k = 1.0f - std::exp(-dt / kVelocitySmoothing);
		s_velocity.x += (raw.x - s_velocity.x) * k;
		s_velocity.y += (raw.y - s_velocity.y) * k;
		s_velocity.z += (raw.z - s_velocity.z) * k;
	}

	static BombBallistics::Launch LaunchNow(TESObjectREFR* vehicle)
	{
		BombBallistics::Launch launch;
		launch.origin = { vehicle->position.x, vehicle->position.y,
			vehicle->position.z - kReleaseDrop * vehicle->scale };
		launch.velocity = BombBallistics::ReleaseVelocity(
			s_velocityValid ? s_velocity : BombBallistics::Vec{}, kEjectSpeed);
		launch.gravity = RoundGravity(vehicle);
		return launch;
	}

	static bool Solve(TESObjectREFR* vehicle, float groundHeight, const SceneQueries::Context& context)
	{
		BombBallistics::Launch launch = LaunchNow(vehicle);
		if (launch.gravity <= 0) return false;
		float expected = groundHeight >= 0
			? BombBallistics::FallTime(launch, vehicle->position.z - groundHeight * 70.0f) : -1;
		float step = BombBallistics::SegmentSeconds(expected, kSegments, kHorizon);
		UInt32 filter = VehicleFilterInfo(vehicle, 37);
		UInt32 vehicleID = vehicle->refID, gearID = PlaneGearCollision::ProxyID(vehicleID);
		BombBallistics::Vec from = launch.origin;
		for (unsigned i = 1; i <= kSegments; ++i) {
			BombBallistics::Vec to = BombBallistics::At(launch, step * i);
			float fraction = 1.0f;
			bool complete = false;
			if (SceneQueries::ProbeRay(context,
					{{from.x, from.y, from.z}, {to.x, to.y, to.z}, filter, true, vehicleID, gearID},
					{&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete})
				&& complete && fraction >= 0 && fraction < 1.0f) {
				s_impact = { from.x + (to.x - from.x) * fraction, from.y + (to.y - from.y) * fraction,
					from.z + (to.z - from.z) * fraction };
				s_eta = step * (i - 1 + fraction);
				return true;
			}
			if (!complete) return false;
			from = to;
		}
		return false;
	}

	static void Present()
	{
		UInt8* tile = SightTile();
		float sx, sy;
		unsigned w = 0, h = 0;
		if (!tile || !ThermalView::WorldToScreen(s_impact, &sx, &sy) || sx < 0 || sx > 1.0f
			|| sy < 0 || sy > 1.0f || !PostFx::ScreenSize(&w, &h) || !h) {
			Show(false);
			return;
		}
		Show(true);
		TileFloat(tile, "x", sx * kHudHeight * (float)w / (float)h - kPipHalf);
		TileFloat(tile, "y", sy * kHudHeight - kPipHalf);
		int tenths = (int)(s_eta * 10.0f + 0.5f);
		if (tenths != s_etaTenths) {
			s_etaTenths = tenths;
			char text[16];
			sprintf_s(text, "%.1fs", tenths * 0.1f);
			TileString(HudTileChild(tile, "bombEta"), "string", text);
		}
	}

	static void FollowRelease(float dt)
	{
		if (!s_track.refID) return;
		s_track.age += dt;
		TESForm* form = LookupForm(s_track.refID);
		Projectile* p = form && form->typeID == kFormType_MissileProjectile ? (Projectile*)form : nullptr;
		bool same = p && (UInt32)p == s_track.identity && !p->IsDeleted();
		if (same) s_track.last = p->position;
		if (!same || p->hasImpacted || s_track.age > kTrackSeconds) {
			float dx = s_track.last.x - s_track.predicted.x, dy = s_track.last.y - s_track.predicted.y;
			Log("bomb sight: %08X %s after %.1fs at %.0f/%.0f/%.0f, predicted %.0f/%.0f/%.0f in %.1fs, miss %.0f",
				s_track.refID, same && p->hasImpacted ? "impacted" : "lost", s_track.age,
				s_track.last.x, s_track.last.y, s_track.last.z, s_track.predicted.x, s_track.predicted.y,
				s_track.predicted.z, s_track.predictedEta, std::sqrt(dx * dx + dy * dy));
			if (s_track.age > 0.5f && s_track.age <= kTrackSeconds) Showtime::Play(Showtime::Cue::Nuke);
			s_track = Track();
		}
	}

	void Update(TESObjectREFR* vehicle, const Config& config, float dt, bool active,
		float groundHeight, const SceneQueries::Context& context)
	{
		if (!vehicle) { Hide(); return; }
		MeasureVelocity(vehicle, dt);
		if (std::isfinite(dt) && dt > 0) FollowRelease(dt);
		bool armed = active && DrivingWeapons::PayloadFitted(config)
			&& DrivingWeapons::Payload(config) == VertibirdHardpoints::kNuke
			&& !DrivingWeapons::Stowed()
			&& !VertibirdHardpoints::ReleaseTooLow(VertibirdHardpoints::kNuke, groundHeight, config.nukeMinHeight)
			&& DashboardAccess::Tier(vehicle->refID, config) >= config.weaponTier
			&& !MissileCamera::Active();
		if (!armed) { Show(false); s_eta = -1; return; }
		s_solveTimer -= dt;
		if (s_solveTimer <= 0) {
			s_solveTimer = kSolveInterval;
			if (!Solve(vehicle, groundHeight, context)) s_eta = -1;
		}
		if (!std::isfinite(s_eta) || s_eta < kMinDisplayEta) {
			Show(false);
			return;
		}
		Present();
	}

	void Release(TESObjectREFR* vehicle, NiVector3& origin, float* direction, float& speed)
	{
		BombBallistics::Launch launch = LaunchNow(vehicle);
		origin = { launch.origin.x, launch.origin.y, launch.origin.z };
		speed = BombBallistics::Length(launch.velocity);
		if (!std::isfinite(speed) || speed < 1.0f) {
			direction[0] = direction[1] = 0;
			direction[2] = -1;
			speed = kEjectSpeed;
			return;
		}
		direction[0] = launch.velocity.x / speed;
		direction[1] = launch.velocity.y / speed;
		direction[2] = launch.velocity.z / speed;
	}

	void NoteRelease(UInt32 projectileRefID)
	{
		TESForm* form = LookupForm(projectileRefID);
		s_track = Track();
		if (!form || form->typeID != kFormType_MissileProjectile) return;
		s_track.refID = projectileRefID;
		s_track.identity = (UInt32)form;
		s_track.last = ((Projectile*)form)->position;
		s_track.predicted = s_impact;
		s_track.predictedEta = s_eta;
		Log("bomb sight: release %08X velocity %.0f/%.0f/%.0f valid %u, predicted %.0f/%.0f/%.0f in %.1fs",
			projectileRefID, s_velocity.x, s_velocity.y, s_velocity.z, s_velocityValid ? 1u : 0,
			s_impact.x, s_impact.y, s_impact.z, s_eta);
	}

	void Hide()
	{
		Show(false);
		s_eta = -1;
	}

	void Reset()
	{
		s_shown = true;
		Show(false);
		s_vehicleID = 0;
		s_velocityValid = false;
		s_solveTimer = 0;
		s_eta = -1;
		s_track = Track();
	}
}
