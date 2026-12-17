#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "ChaseOrbit.h"
#include "ChaseAim.h"
#include "CameraMotionPolicy.h"
#include "SteadyChasePolicy.h"
#include "RiderFirstPerson.h"
#include "drivables/Config.h"
#include "drivables/FlightQuery.h"
#include "drivables/SceneApi.h"
#include "drivables/SteadyFrame.h"
#include "dynamics/SteadyFrameCore.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables {
	struct GroundContactTrace;
	UInt32 DrivablesFrame();
	bool ProbeGround(float x, float y, float z, UInt32 filterInfo, float* outZ,
		int* outMaterial, TESForm** outBaseForm, TESObjectREFR* ignoreA,
		TESObjectREFR* ignoreB, UInt32* outOwnerRefID, UInt8** outHkBody,
		NiVector3* outNormal, GroundContactTrace* outTrace);
}

namespace Drivables::ChaseOrbit {
	struct Shape {
		float boom = 1, drop = 0;
	};

	constexpr float kDegrees = 0.01745329f;
	//per camera frame share of the seat's measured position that replaces the held one
	constexpr float kAnchorFollow = 0.1f;
	//per camera frame share of the way between the mouse's aim and the ride
	constexpr float kAimBlend = 0.15f;
	//units the camera keeps outside the hull's footprint when the low orbit shortens the boom
	constexpr float kHullClear = 20.0f;
	//a camera pushed this close to the ride's aim point looks where the mouse points
	constexpr float kAimNearest = 60.0f;
	//units over the ride's top, the rider's head on an open ride, the sighting view passes
	constexpr float kAimClear = 30.0f;
	//per camera frame share of the way the sighting lead's height follows the ride's, a bounce or a lagging anchor leaves the view alone
	constexpr float kClearFollow = 0.02f;
	//1/s, rate the smoothed rider eye height tracks animated head bob on horses and steady chase rides
	constexpr float kEyeFollowRate = 1.2f;
	//steepest the view tilts up from the lowest orbit
	constexpr float kTiltLimit = 85.0f * kDegrees;

	struct Armed {
		UInt32 frame = 0, vehicle = 0, ride = 0;
		bool valid = false, sighting = false, exposedRider = false, hopper = false;
		bool steadyChase = false, livingMount = false, airborne = false, holdHorseEye = false;
		float lowBoom = 1, highBoom = 1, lowDrop = 0, floor = 0, lowAngle = 0, highAngle = 0, topAngle = 0;
		float pivotAbove = 0, aimHeight = 0.5f, heightOffset = 0, dt = 0;
		float exitWeight = 0;
		NiVector3 exitLanding = NiVector3(0, 0, 0);
	};

	//hull shape bounds in the hull's own axes, x forward, game units
	struct Bounds {
		UInt32 refID = 0;
		bool valid = false, logged = false;
		float centreX = 0, centreY = 0, top = 0, bottom = 0, rear = 0, side = 0, height = 0;
	};

	static Armed s_armed;
	static float s_footAnchorHeight = 0;
	static bool s_haveFootAnchor = false;

	constexpr float kRiderAnchorRadius = 512.f;
	constexpr float kStandingEyeHeight = 110.f;
	static UInt32 s_resumeHorse = 0;
	static float s_resumeBoom = 0;
	static bool s_resumeRepairLogged = false;

	static bool NearRider(const NiVector3& point, const NiVector3& rider)
	{
		float x = point.x - rider.x, y = point.y - rider.y, z = point.z - rider.z;
		return x * x + y * y + z * z < kRiderAnchorRadius * kRiderAnchorRadius;
	}

	void ResumeHorse(unsigned horse, float boom)
	{
		Disarm();
		s_resumeHorse = horse;
		s_resumeBoom = boom;
		s_resumeRepairLogged = false;
	}

	bool RestoreResumeAnchor(unsigned owner, PlayerCharacter* player, NiVector3& anchor, NiVector3& desired, NiVector3& look)
	{
		if (!owner || owner != s_resumeHorse || !player) return false;
		float x = desired.x - anchor.x, y = desired.y - anchor.y, z = desired.z - anchor.z;
		float limit = 2.f * s_resumeBoom + kRiderAnchorRadius;
		if (NearRider(anchor, player->position) && x * x + y * y + z * z <= limit * limit) return false;
		NiVector3 eye = player->position;
		eye.z += kStandingEyeHeight;
		if (!std::isfinite(eye.x) || !std::isfinite(eye.y) || !std::isfinite(eye.z)) return false;
		const float len = s_resumeBoom;
		if (!(len > 1 && std::isfinite(len))) return false;
		float pitch = player->rotation.x, yaw = player->rotation.z;
		if (!std::isfinite(pitch) || !std::isfinite(yaw)) return false;
		float flat = len * std::cos(pitch);
		desired = {eye.x - std::sin(yaw) * flat, eye.y - std::cos(yaw) * flat, eye.z + std::sin(pitch) * len};
		if (!s_resumeRepairLogged) {
			Log("horse camera: restored load anchor %.1f/%.1f/%.1f at rider %.1f/%.1f/%.1f", anchor.x, anchor.y, anchor.z, eye.x, eye.y, eye.z);
			s_resumeRepairLogged = true;
		}
		anchor = eye;
		look = eye;
		return true;
	}

	void SampleFootAnchor(PlayerCharacter* player, const NiVector3& anchor)
	{
		const float height = anchor.z - player->position.z;
		s_haveFootAnchor = height > 0 && NearRider(anchor, player->position);
		if (s_haveFootAnchor) s_footAnchorHeight = height;
	}

	static Bounds s_bounds;
	static NiVector3 s_anchorLocal(0, 0, 0);
	static float s_headZ = 0;
	static bool s_headValid = false;
	static UInt32 s_anchorVehicle = 0;

	static float FrameTop() { return s_headValid ? std::fmax(s_bounds.top, s_headZ) : s_bounds.top; }

	//diagonal of the hull's length and its height up to the rider's head
	static float FrameSize(UInt32 refID)
	{
		float length = s_bounds.rear * 2;
		float height = (s_anchorVehicle == refID ? FrameTop() : s_bounds.top) - s_bounds.bottom;
		return std::sqrt(length * length + height * height);
	}
	static bool s_floorLogged = false, s_pivotLogged = false;
	static UInt32 s_aimLogged = 0, s_sightLogged = 0, s_clearRide = 0, s_sightLoggedAt = 0;
	static bool s_sightSettledLogged = false;
	static float s_extent = 0, s_tilt = 0;
	//the orbit as last planned: the boom's length before shaping, the pivot's height, the clear point's height over that pivot
	static float s_boom = 0, s_pivotZ = 0, s_clearOver = 0;
	static ChaseAim::State s_aim;
	static SteadyChasePolicy::PivotState s_steadyPivot;
	static SteadyChasePolicy::FloorState s_floor;
	static Plan s_plan;
	static NiVector3 s_steadyPivotPos(0, 0, 0), s_steadyRidePos(0, 0, 0);
	static UInt32 s_steadyPivotRef = 0, s_steadyRideRef = 0;
	static bool s_steadyPivotValid = false, s_steadyRideValid = false;
	static float s_horseEyeOverFeet = 0;
	static UInt32 s_horseEyeRide = 0, s_horseEyeFrame = 0;

	static float Smooth(float t)
	{
		t = std::fmax(0.0f, std::fmin(1.0f, t));
		return t * t * (3 - 2 * t);
	}

	static Shape CurveFor(const Armed& a, float elevation)
	{
		Shape shape;
		if (elevation < 0 && a.lowAngle > 0) {
			float t = Smooth(-elevation / a.lowAngle);
			shape.boom = 1 + (a.lowBoom - 1) * t;
			shape.drop = a.lowDrop * t;
		} else if (elevation > 0 && a.highAngle > 0)
			shape.boom = 1 + (a.highBoom - 1) * Smooth(elevation / a.highAngle);
		return shape;
	}

	//the curve for a boom reaching across, a framed ride's low orbit shortens the gap behind its hull, never the hull itself
	static Shape Fitted(const Armed& a, float elevation, float across, float extent)
	{
		Shape shape = CurveFor(a, elevation);
		if (extent > 0 && across > 1) {
			if (shape.boom < 1) shape.boom = (extent + std::fmax(0.0f, across - extent) * shape.boom) / across;
			shape.boom = std::fmax(shape.boom, std::fmin(1.0f, (extent + kHullClear) / across));
		}
		return shape;
	}

	static float Finite(float value, float fallback) { return std::isfinite(value) ? value : fallback; }

	static float EyeFollowAlpha(float dt)
	{
		float step = std::isfinite(dt) && dt > 0 ? (dt > SteadyChasePolicy::kLongFrame ? SteadyChasePolicy::kLongFrame : dt) : (1.0f / 60.0f);
		return 1.0f - std::exp(-kEyeFollowRate * step);
	}

	static Armed FromConfig(const Config& c)
	{
		Armed a;
		a.lowBoom = Finite(c.camOrbitLowBoom, 1);
		a.highBoom = Finite(c.camOrbitHighBoom, 1);
		a.lowDrop = Finite(c.camOrbitLowDrop, 0);
		a.floor = Finite(c.camOrbitFloor, 0);
		a.lowAngle = Finite(c.camOrbitLowAngle, 0) * kDegrees;
		a.highAngle = Finite(c.camOrbitHighAngle, 0) * kDegrees;
		a.topAngle = Finite(c.camOrbitTopAngle, 0) * kDegrees;
		a.pivotAbove = Finite(c.camFramePivotAbove, 0);
		a.aimHeight = std::fmax(0.0f, std::fmin(1.0f, Finite(c.camFrameAimHeight, 0.5f)));
		a.exposedRider = HasExposedOccupants(c);
		a.hopper = c.hopper != 0;
		a.steadyChase = CameraMotionPolicy::SteadyChase(c.cameraMotion) && !c.fixedWing && !IsVtolAircraft(c);
		a.livingMount = c.livingMount != 0;
		return a;
	}

	static bool ReadBounds(TESObjectREFR* vehicle, Bounds& out)
	{
		FlightShell::Vec3 low, high;
		if (!FlightQuery::ReadShapeAabb(vehicle, low, high)) return false;
		out.centreX = (low.x + high.x) * 0.5f;
		out.centreY = (low.y + high.y) * 0.5f;
		out.top = high.z;
		out.bottom = low.z;
		out.rear = out.centreX - low.x;
		out.side = out.centreY - low.y;
		out.height = high.z - low.z;
		return std::isfinite(out.rear) && out.rear > 1 && std::isfinite(out.top) && out.height > 1;
	}

	bool HasBounds(unsigned vehicleRefID) { return vehicleRefID && s_bounds.valid && s_bounds.refID == vehicleRefID; }

	bool FramedBoom(const Config& config, TESObjectREFR* vehicle, float gap, float speedShare, float fovScale, float& boom)
	{
		gap = Finite(gap, 0);
		if (!vehicle || !(config.camFrameGap > 0) || gap <= 0) return false;
		if (s_bounds.refID != vehicle->refID || !s_bounds.valid) {
			bool logged = s_bounds.refID == vehicle->refID && s_bounds.logged;
			s_bounds = Bounds();
			s_bounds.refID = vehicle->refID;
			s_bounds.valid = ReadBounds(vehicle, s_bounds);
			s_bounds.logged = logged;
			s_pivotLogged = false;
		}
		if (!s_bounds.valid) return false;
		float share = std::fmax(0.0f, std::fmin(1.0f, Finite(speedShare, 0)));
		float eased = 1 - (1 - share) * (1 - share) * (1 - share);
		float tall = std::fmax(0.0f, s_bounds.height - Finite(config.camFrameTallFrom, s_bounds.height));
		float scale = std::isfinite(fovScale) && fovScale > 0.2f ? fovScale : 1;
		float size = FrameSize(vehicle->refID);
		float sizeScale = config.camFrameSize > 0 && std::isfinite(size) && size > 1
			? std::fmin(1.0f, std::fmax(Finite(config.camFrameSizeFloor, 0), size / config.camFrameSize))
			: 1;
		boom = (s_bounds.rear + (gap + Finite(config.camFrameSpeedGap, 0) * eased) * sizeScale + tall) * scale;
		if (!s_bounds.logged) {
			s_bounds.logged = true;
			Log("chase framing: %08X rear %.0f height %.0f top %.0f centre %.0f/%.0f size %.0f gaps x%.2f boom at rest %.0f",
				vehicle->refID, s_bounds.rear, s_bounds.height, s_bounds.top, s_bounds.centreX, s_bounds.centreY,
				size, sizeScale, s_bounds.rear + gap * sizeScale + tall);
		}
		return std::isfinite(boom) && boom > 1;
	}

	//the player has a weapon of its own drawn or coming out, bare hands are not one
	static bool WeaponDrawn()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		BaseProcess* process = pc ? pc->baseProcess : nullptr;
		return process && process->GetWantsWeaponOut() && process->GetWeaponInfo();
	}

	void Arm(const Config& config, unsigned framedVehicleRefID, unsigned rideRefID, bool planeAim,
		float heightOffset, bool airborne, float dt, bool holdHorseEye, float exitWeight, const NiVector3* exitLanding)
	{
		s_armed = FromConfig(config);
		s_armed.frame = DrivablesFrame();
		s_armed.vehicle = framedVehicleRefID && s_bounds.valid && s_bounds.refID == framedVehicleRefID
			? framedVehicleRefID
			: 0;
		s_armed.ride = rideRefID;
		s_armed.sighting = planeAim || WeaponDrawn();
		s_armed.heightOffset = Finite(heightOffset, 0);
		s_armed.airborne = airborne;
		s_armed.holdHorseEye = holdHorseEye;
		if (exitWeight > 0 && exitLanding && s_armed.livingMount) {
			s_armed.exitWeight = exitWeight;
			s_armed.exitLanding = *exitLanding;
		}
		s_armed.dt = Finite(dt, 0);
		s_armed.valid = true;
	}

	void Disarm()
	{
		s_haveFootAnchor = false;
		s_resumeHorse = 0;
		s_armed.valid = false;
		s_steadyPivot = {};
		s_floor = {};
		s_steadyPivotValid = s_steadyRideValid = false;
		s_steadyPivotRef = s_steadyRideRef = 0;
		s_horseEyeRide = 0;
	}

	//the seated rider's eye, the first-person view's own, a closed cab's body is parked on the raised capsule
	static bool RiderEye(NiVector3& eye)
	{
		return s_armed.exposedRider && RiderFirstPerson::BodyEyePosition(PlayerCharacter::GetSingleton(), eye);
	}

	//height of the rider's eye in the hull's axes
	static bool HeadHeight(const NiMatrix33& m, const NiVector3& t, float& z)
	{
		NiVector3 h;
		if (!RiderEye(h)) return false;
		z = m.cr[0][2] * (h.x - t.x) + m.cr[1][2] * (h.y - t.y) + m.cr[2][2] * (h.z - t.z);
		return std::isfinite(z);
	}

	static NiAVObject* FramedRoot()
	{
		TESForm* form = LookupForm(s_armed.vehicle);
		TESObjectREFR* vehicle = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		return vehicle ? (NiAVObject*)GetVehicleNode(vehicle) : nullptr;
	}

	//the hull's place as the chase view follows it, true when the ride steadies it
	static bool HullFrame(NiAVObject* root, NiVector3& t, NiMatrix33& m)
	{
		if (SteadyFrame::Camera(s_armed.vehicle, root->m_transformWorld.translate, root->m_transformWorld.rotate, t, m)) {
			//on a ramp's face the ride's top stands out from the wall, the levelled frame is carried out under it
			const NiMatrix33& raw = root->m_transformWorld.rotate;
			float out = FrameTop() * SteadyFrameCore::RampLean(raw.cr[2][2]);
			t.x += raw.cr[0][2] * out;
			t.y += raw.cr[1][2] * out;
			t.z += (raw.cr[2][2] - 1.0f) * out;
			return true;
		}
		t = root->m_transformWorld.translate;
		m = root->m_transformWorld.rotate;
		if (s_armed.hopper || s_armed.steadyChase) {
			float raw[3][3], flat[3][3];
			for (int r = 0; r < 3; r++)
				for (int c = 0; c < 3; c++) raw[r][c] = m.cr[r][c];
			SteadyFrameCore::Flat(raw, flat);
			for (int r = 0; r < 3; r++)
				for (int c = 0; c < 3; c++) m.cr[r][c] = flat[r][c];
			if (s_armed.hopper) t.z += s_armed.heightOffset;
			return true;
		}
		return false;
	}

	//the orbit centre over the ride's own top, the rider's head when that is higher, carried in the hull's axes
	static bool FramedPivot(const NiVector3& anchor, const NiVector3& d, NiVector3& pivot, float& extent)
	{
		NiAVObject* root = FramedRoot();
		if (!root) return false;
		NiMatrix33 m;
		NiVector3 t;
		bool steady = HullFrame(root, t, m);
		const NiVector3& hull = root->m_transformWorld.translate;
		s_plan.hull[0] = hull.x;
		s_plan.hull[1] = hull.y;
		s_plan.hull[2] = hull.z;
		s_plan.frameZ = t.z;
		float dx = anchor.x - t.x, dy = anchor.y - t.y, dz = anchor.z - t.z;
		NiVector3 local(m.cr[0][0] * dx + m.cr[1][0] * dy + m.cr[2][0] * dz,
			m.cr[0][1] * dx + m.cr[1][1] * dy + m.cr[2][1] * dz,
			m.cr[0][2] * dx + m.cr[1][2] * dy + m.cr[2][2] * dz);
		if (!std::isfinite(local.x) || !std::isfinite(local.y) || !std::isfinite(local.z)) return false;
		float headZ = 0;
		//over the hull as it stands, the steadied frame is placed from this height
		bool head = HeadHeight(root->m_transformWorld.rotate, root->m_transformWorld.translate, headZ);
		if (s_anchorVehicle != s_armed.vehicle) {
			s_anchorVehicle = s_armed.vehicle;
			s_anchorLocal = local;
			s_headValid = false;
		} else if (steady)
			s_anchorLocal = local;
		else {
			s_anchorLocal.x += (local.x - s_anchorLocal.x) * kAnchorFollow;
			s_anchorLocal.y += (local.y - s_anchorLocal.y) * kAnchorFollow;
			s_anchorLocal.z += (local.z - s_anchorLocal.z) * kAnchorFollow;
		}
		if (head && !s_headValid) {
			s_headZ = headZ;
			s_headValid = true;
			Log("chase framing: %08X rider eye %.0f over the hull origin, top %.0f, size %.0f", s_armed.vehicle, headZ,
				s_bounds.top, FrameSize(s_armed.vehicle));
		} else if (head)
			s_headZ += (headZ - s_headZ) * (s_armed.steadyChase ? EyeFollowAlpha(s_armed.dt) : kAnchorFollow);
		float top = FrameTop();
		//the hull's footprint from its centre along the camera's heading
		float ux = m.cr[0][0] * d.x + m.cr[1][0] * d.y, uy = m.cr[0][1] * d.x + m.cr[1][1] * d.y;
		float across = std::sqrt(ux * ux + uy * uy);
		extent = 0;
		if (across > 0.001f) {
			ux = std::fabs(ux / across);
			uy = std::fabs(uy / across);
			extent = std::fmin(ux > 0.001f ? s_bounds.rear / ux : 1e9f, uy > 0.001f ? s_bounds.side / uy : 1e9f);
		}
		float lx = s_bounds.centreX - s_anchorLocal.x, ly = s_bounds.centreY - s_anchorLocal.y;
		float lz = top + s_armed.pivotAbove - s_anchorLocal.z;
		pivot = NiVector3(anchor.x + m.cr[0][0] * lx + m.cr[0][1] * ly + m.cr[0][2] * lz,
			anchor.y + m.cr[1][0] * lx + m.cr[1][1] * ly + m.cr[1][2] * lz,
			anchor.z + m.cr[2][0] * lx + m.cr[2][1] * ly + m.cr[2][2] * lz);
		if (!s_pivotLogged) {
			s_pivotLogged = true;
			Log("chase framing: %08X pivot moved %.0f/%.0f/%.0f from the engine anchor %.0f/%.0f/%.0f, hull top %.0f eye %.0f",
				s_armed.vehicle, lx, ly, lz, s_anchorLocal.x, s_anchorLocal.y, s_anchorLocal.z, s_bounds.top,
				s_headValid ? s_headZ : -1.0f);
		}
		return std::isfinite(pivot.x) && std::isfinite(pivot.y) && std::isfinite(pivot.z);
	}

	//the point the chase view looks at, aimHeight of the way from the ride's bottom to its top or the rider's head,
	//or with over above zero the point that many units above that top
	static bool AimPoint(NiVector3& point, float over = 0)
	{
		if (s_armed.vehicle && s_armed.ride == s_armed.vehicle) {
			float top = FrameTop();
			float lz = over > 0 ? top + over : s_bounds.bottom + (top - s_bounds.bottom) * s_armed.aimHeight;
			if (s_armed.steadyChase && s_steadyPivotValid && s_steadyPivotRef == s_armed.vehicle) {
				point = NiVector3(s_steadyPivotPos.x, s_steadyPivotPos.y,
					s_steadyPivotPos.z + (lz - (top + s_armed.pivotAbove)));
			} else {
				NiAVObject* root = FramedRoot();
				if (!root) return false;
				NiMatrix33 m;
				NiVector3 t;
				HullFrame(root, t, m);
				float lx = s_bounds.centreX, ly = s_bounds.centreY;
				point = NiVector3(t.x + m.cr[0][0] * lx + m.cr[0][1] * ly + m.cr[0][2] * lz,
					t.y + m.cr[1][0] * lx + m.cr[1][1] * ly + m.cr[1][2] * lz,
					t.z + m.cr[2][0] * lx + m.cr[2][1] * ly + m.cr[2][2] * lz);
			}
		} else {
			//a ride without a hull, a horse, stands on its position and reaches to the rider's head, eased in steady chase
			TESForm* form = s_armed.ride ? LookupForm(s_armed.ride) : nullptr;
			TESObjectREFR* ride = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			if (!ride) return false;
			UInt32 frame = DrivablesFrame();
			if (!s_armed.holdHorseEye || s_horseEyeRide != s_armed.ride) {
				NiVector3 eye;
				if (!RiderEye(eye) || (s_armed.livingMount && !NearRider(eye, ride->position))) return false;
				float measured = eye.z - ride->position.z;
				if (!(measured > 0) || !std::isfinite(measured)) return false;
				if (!s_armed.steadyChase || s_horseEyeRide != s_armed.ride)
					s_horseEyeOverFeet = measured;
				else if (s_horseEyeFrame != frame)
					s_horseEyeOverFeet += (measured - s_horseEyeOverFeet) * EyeFollowAlpha(s_armed.dt);
				s_horseEyeFrame = frame;
				s_horseEyeRide = s_armed.ride;
			}
			float overFeet = s_horseEyeOverFeet;
			NiVector3 base = s_armed.steadyChase && s_steadyRideValid && s_steadyRideRef == s_armed.ride
				? s_steadyRidePos
				: ride->position;
			point = NiVector3(base.x, base.y, over > 0 ? base.z + overFeet + over : base.z + overFeet * s_armed.aimHeight);
		}
		return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
	}

	static void ViewAngles(const NiVector3& from, const NiVector3& to, float& pitch, float& yaw)
	{
		float x = to.x - from.x, y = to.y - from.y, z = to.z - from.z;
		pitch = std::atan2(z, std::sqrt(x * x + y * y)) / kDegrees;
		yaw = std::atan2(x, y) / kDegrees;
	}

	bool Reshape(NiVector3& desired, const NiVector3& anchor, NiVector3& look, NiVector3& centre, bool& framed)
	{
		UInt32 frame = DrivablesFrame();
		s_tilt = 0;
		if (!s_armed.valid || frame - s_armed.frame > 1) return false;
		NiVector3 d(desired.x - anchor.x, desired.y - anchor.y, desired.z - anchor.z);
		float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
		if (!std::isfinite(length) || length < 1) return false;
		float elevation = std::asin(std::fmax(-1.0f, std::fmin(1.0f, d.z / length)));
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		//the orbit goes no lower than the low shape's end, looking further up tilts the view from there
		if (pc && s_armed.lowAngle > 0 && elevation < -s_armed.lowAngle) {
			float bx = -std::sin(pc->rotation.z), by = -std::cos(pc->rotation.z);
			float along = d.x * bx + d.y * by;
			float sideX = d.x - bx * along, sideY = d.y - by * along;
			float flat = length * std::cos(s_armed.lowAngle);
			float reach = std::sqrt(std::fmax(0.0f, flat * flat - sideX * sideX - sideY * sideY));
			d = NiVector3(bx * reach + sideX, by * reach + sideY, -length * std::sin(s_armed.lowAngle));
			s_tilt = -s_armed.lowAngle - elevation;
			elevation = -s_armed.lowAngle;
		}
		//past straight up the camera turns over the pivot, so the climb stops at topAngle along its own azimuth
		if (s_armed.topAngle > 0 && elevation > s_armed.topAngle) {
			float flat = length * std::cos(s_armed.topAngle);
			float horiz = std::sqrt(d.x * d.x + d.y * d.y);
			float ux = horiz > 1e-3f ? d.x / horiz : (pc ? -std::sin(pc->rotation.z) : 0.0f);
			float uy = horiz > 1e-3f ? d.y / horiz : (pc ? -std::cos(pc->rotation.z) : -1.0f);
			d = NiVector3(ux * flat, uy * flat, length * std::sin(s_armed.topAngle));
			elevation = s_armed.topAngle;
		}
		NiVector3 exitShift(0, 0, 0);
		NiVector3 pivot = anchor;
		float extent = 0;
		s_plan = Plan();
		framed = s_armed.vehicle && FramedPivot(anchor, d, pivot, extent);
		NiVector3 followed = pivot;
		if (framed) {
			s_steadyRideValid = false;
			if (s_armed.steadyChase) {
				//the hull can advance out of step with the camera clock
				SteadyChasePolicy::Vec smoothed = SteadyChasePolicy::StepPivot(s_steadyPivot, s_armed.vehicle, frame,
					{pivot.x, pivot.y, pivot.z}, s_armed.dt, s_armed.airborne, SteadyChasePolicy::Axes::Height);
				pivot = NiVector3(smoothed.x, smoothed.y, smoothed.z);
				s_steadyPivotPos = pivot;
				s_steadyPivotRef = s_armed.vehicle;
				s_steadyPivotValid = true;
			} else s_steadyPivotValid = false;
		} else {
			pivot = anchor;
			extent = 0;
			s_steadyPivotValid = false;
			TESForm* form = (s_armed.steadyChase || s_armed.exitWeight > 0) && s_armed.livingMount && s_armed.ride ? LookupForm(s_armed.ride) : nullptr;
			TESObjectREFR* ride = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			if (s_armed.exitWeight > 0 && ride && pc) {
				const auto& landing = s_armed.exitLanding;
				exitShift = {ride->position.x - pc->position.x + landing.x, ride->position.y - pc->position.y + landing.y,
					ride->position.z - pc->position.z + landing.z};
				//the native anchor can already have followed the animated rider down
				if (s_haveFootAnchor || s_resumeHorse == s_armed.ride) {
					float height = s_haveFootAnchor ? s_footAnchorHeight : kStandingEyeHeight;
					exitShift.z = ride->position.z + landing.z + height - anchor.z;
				}
			}
			if (ride && s_armed.steadyChase) {
				followed = ride->position;
				SteadyChasePolicy::Vec smoothed = SteadyChasePolicy::StepPivot(s_steadyPivot, s_armed.ride, frame,
					{ride->position.x, ride->position.y, ride->position.z}, s_armed.dt, s_armed.airborne);
				s_steadyRidePos = NiVector3(smoothed.x, smoothed.y, smoothed.z);
				s_steadyRideRef = s_armed.ride;
				s_steadyRideValid = true;
				pivot = NiVector3(anchor.x + (smoothed.x - ride->position.x),
					anchor.y + (smoothed.y - ride->position.y),
					anchor.z + (smoothed.z - ride->position.z));
				//use the smoothed centre in native collision so 0x94a0c0 orbits it instead of raw anchor
				framed = true;
			} else {
				s_steadyRideValid = false;
				float lift = 0;
				if (SteadyFrame::AnchorLift(lift)) pivot.z += lift;
			}
		}
		centre = pivot;
		Shape shape = Fitted(s_armed, elevation, std::sqrt(d.x * d.x + d.y * d.y), extent);
		NiVector3 shaped(pivot.x + d.x * shape.boom, pivot.y + d.y * shape.boom,
			pivot.z + d.z * shape.boom - shape.drop);
		if (s_armed.exitWeight > 0) {
			float w = s_armed.exitWeight;
			shaped.x += (desired.x + exitShift.x - shaped.x) * w;
			shaped.y += (desired.y + exitShift.y - shaped.y) * w;
			shaped.z += (desired.z + exitShift.z - shaped.z) * w;
			centre = {pivot.x + exitShift.x * w, pivot.y + exitShift.y * w, pivot.z + (anchor.z + exitShift.z - pivot.z) * w};
			framed = true;
		}
		if (s_armed.floor > 0) {
			float ground = 0;
			bool hasGround = false;
			if (shaped.z < pivot.z) {
				UInt32 filter = 0;
				if (pc) ((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(pc, &filter);
				filter = (filter & 0xFFFF0000) | 37;
				//from the pivot height so a camera planned underground still finds the surface above it
				hasGround = ProbeGround(shaped.x, shaped.y, pivot.z, filter, &ground, nullptr, nullptr, nullptr,
								nullptr, nullptr, nullptr, nullptr, nullptr)
					&& std::isfinite(ground);
			}
			UInt32 floorOwner = s_armed.ride ? s_armed.ride : s_armed.vehicle;
			float lift = SteadyChasePolicy::StepFloor(s_floor, floorOwner, frame, shaped.z, ground, hasGround,
				s_armed.floor, s_armed.dt, s_armed.steadyChase);
			s_plan.floorLift = lift;
			if (lift > 0) {
				shaped.z += lift;
				if (!s_floorLogged && hasGround) {
					s_floorLogged = true;
					Log("chase orbit: floor holds the camera at %.1f over ground %.1f, elevation %.1f",
						shaped.z, ground, elevation / kDegrees);
				}
			}
		}
		if (!std::isfinite(shaped.x) || !std::isfinite(shaped.y) || !std::isfinite(shaped.z)) return false;
		look = NiVector3(look.x + shaped.x - desired.x, look.y + shaped.y - desired.y, look.z + shaped.z - desired.z);
		s_extent = extent;
		s_boom = length;
		s_pivotZ = pivot.z;
		s_plan.pivotIn[0] = followed.x;
		s_plan.pivotIn[1] = followed.y;
		s_plan.pivotIn[2] = followed.z;
		s_plan.pivotOut[0] = pivot.x;
		s_plan.pivotOut[1] = pivot.y;
		s_plan.pivotOut[2] = pivot.z;
		s_plan.orbitZ = shaped.z;
		s_plan.frame = frame;
		desired = shaped;
		return true;
	}

	const Plan& LastPlan() { return s_plan; }

	//the point turned up about the camera by the look beyond the lowest orbit
	static NiVector3 Tilted(const NiVector3& camera, const NiVector3& point, float tilt)
	{
		float x = point.x - camera.x, y = point.y - camera.y, z = point.z - camera.z;
		float flat = std::sqrt(x * x + y * y);
		if (!(tilt > 0) || flat < 1) return point;
		float reach = std::sqrt(flat * flat + z * z);
		float pitch = std::fmin(std::atan2(z, flat) + tilt, kTiltLimit);
		float scale = reach * std::cos(pitch) / flat;
		return NiVector3(camera.x + x * scale, camera.y + y * scale, camera.z + reach * std::sin(pitch));
	}

	//degrees the sighting view looks off the mouse's line, from the planned orbit and the point over the ride's top
	static float SightLead(bool advance)
	{
		NiVector3 clear;
		if (!(s_boom > 1) || !AimPoint(clear, kAimClear)) return 0;
		float over = clear.z - s_pivotZ;
		if (s_clearRide != s_armed.ride) {
			s_clearRide = s_armed.ride;
			s_clearOver = over;
		} else if (advance) s_clearOver += (over - s_clearOver) * kClearFollow;
		if (!std::isfinite(s_clearOver)) {
			s_clearRide = 0;
			return 0;
		}
		float low = s_armed.lowAngle > 0 ? -s_armed.lowAngle : -kTiltLimit;
		return ChaseAim::Lead(low / kDegrees, kTiltLimit / kDegrees, [](float elevation, float& up, float& across) {
			float e = elevation * kDegrees, flat = s_boom * std::cos(e);
			Shape shape = Fitted(s_armed, e, flat, s_extent);
			up = s_boom * std::sin(e) * shape.boom - shape.drop - s_clearOver;
			across = flat * shape.boom;
		});
	}

	void Aim(const NiVector3& camera, NiVector3& look, bool advance)
	{
		NiVector3 ride(0, 0, 0);
		bool haveRide = s_armed.valid && s_armed.ride && AimPoint(ride);
		float dx = haveRide ? ride.x - camera.x : 0, dy = haveRide ? ride.y - camera.y : 0, dz = haveRide ? ride.z - camera.z : 0;
		float reach = std::sqrt(dx * dx + dy * dy + dz * dz);
		haveRide = haveRide && reach > kAimNearest;
		bool onRide = haveRide && !s_armed.sighting;
		NiVector3 mouseLook = look;
		if (haveRide) ride = Tilted(camera, ride, s_tilt);
		float lead = haveRide ? SightLead(advance) : 0;
		ChaseAim::Vec3 shown = ChaseAim::Step(s_aim, {camera.x, camera.y, camera.z}, {mouseLook.x, mouseLook.y, mouseLook.z},
			{ride.x, ride.y, ride.z}, lead, haveRide, s_armed.sighting, advance, kAimBlend);
		if (!haveRide) return;
		look = NiVector3(shown.x, shown.y, shown.z);
		if (s_armed.exitWeight > 0) {
			float pitch, yaw, footPitch, footYaw;
			ViewAngles(camera, look, pitch, yaw);
			ViewAngles(camera, mouseLook, footPitch, footYaw);
			float w = s_armed.exitWeight;
			auto turned = ChaseAim::Turned({camera.x, camera.y, camera.z}, shown, (footPitch - pitch) * w,
				std::remainder(footYaw - yaw, 360.f) * w);
			look = NiVector3(turned.x, turned.y, turned.z);
		}
		if (!s_armed.sighting) s_sightLogged = 0;
		else {
			UInt32 now = GetTickCount();
			bool first = s_sightLogged != s_armed.ride;
			bool settled = !first && !s_sightSettledLogged && now - s_sightLoggedAt > 1500;
			if (first || settled) {
				if (first) {
					s_sightLogged = s_armed.ride;
					s_sightLoggedAt = now;
					s_sightSettledLogged = false;
				} else s_sightSettledLogged = true;
				PlayerCharacter* pc = PlayerCharacter::GetSingleton();
				float origin = pc ? pc->position.z : 0;
				NiVector3 eye;
				bool haveEye = RiderEye(eye);
				Log("chase orbit: %08X sights %.1f off the mouse's line %s, boom %.0f, clear point %.0f over the pivot, "
					"pivot %.0f eye %.0f camera %.0f over the origin",
					s_armed.ride, lead, first ? "at the draw" : "settled", s_boom, s_clearOver, s_pivotZ - origin,
					haveEye ? eye.z - origin : 0, camera.z - origin);
			}
		}
		if (onRide && s_aimLogged != s_armed.ride) {
			s_aimLogged = s_armed.ride;
			float mousePitch, ridePitch, yaw;
			ViewAngles(camera, mouseLook, mousePitch, yaw);
			ViewAngles(camera, ride, ridePitch, yaw);
			Log("chase orbit: %08X looks at the ride %.0f u from the camera, %.1f up against the mouse's %.1f, hull footprint %.0f",
				s_armed.ride, reach, ridePitch, mousePitch, s_extent);
		}
	}
}
