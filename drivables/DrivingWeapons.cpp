#include "VehicleProfiles.h"
#include "nvse/GameAPI.h"
#include "RideControls.h"
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "DrivingWeapons.h"
#include "WeaponCadence.h"
#include "DrivingWeaponsAccess.h"
#include "Config.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "HavokBodyApi.h"
#include "VehiclePersistence.h"
#include "VehicleCombat.h"
#include "VehicleServiceAccess.h"
#include "MountInput.h"
#include "RaceWeapons.h"
#include "ThermalView.h"
#include "MissileCamera.h"
#include "MissileFlightRuntime.h"
#include "MissileRideAccess.h"
#include "NuclearRack.h"
#include "Plane.h"
#include "PlaneGearCollision.h"
#include "dynamics/PlaneAim.h"
#include "DashboardRuntime.h"
#include "audio/LoopApi.h"
#include "audio/CueApi.h"
#include "Log.h"
#include <cmath>
#include <cstring>

namespace Drivables::DrivingWeapons
{
	static float s_fireTimer = 0, s_ammoMsgTimer = 0;
	static float s_fixedWingTimer = 0;
	static float s_missileTimer = 0;
	static bool s_missileKeyPrev = false;
	static float s_readyHold = 0;
	static bool s_readyLong = false;
	static NiMatrix33 s_gunRestLocal;
	static UInt32 s_gunRestRef = 0;
	static float s_gunAim[3] = {};
	static NiVector3 s_gunAimPoint = { 0, 0, 0 };
	static NiVector3 s_fixedWingOrigin = { 0, 0, 0 };
	static bool s_gunAimValid = false;
	static float s_barrelDir[3] = { 0, 1.0f, 0 };
	static bool s_barrelValid = false;
	static bool s_gunStowed = false;
	static bool s_gunLoopFed = false;
	constexpr float kMissileDeniedGain = 0.398f;

	static void RotateToward(float* d, const float* t, float maxRad)
	{
		float dot = d[0] * t[0] + d[1] * t[1] + d[2] * t[2];
		if (dot > 1.0f) dot = 1.0f; else if (dot < -1.0f) dot = -1.0f;
		float ang = acosf(dot);
		if (ang <= maxRad) { d[0] = t[0]; d[1] = t[1]; d[2] = t[2]; return; }
		float ax = d[1] * t[2] - d[2] * t[1];
		float ay = d[2] * t[0] - d[0] * t[2];
		float az = d[0] * t[1] - d[1] * t[0];
		float al = sqrtf(ax * ax + ay * ay + az * az);
		if (al < 1.0e-5f) return;
		ax /= al; ay /= al; az /= al;
		float c = cosf(maxRad), sn = sinf(maxRad), oc = 1.0f - c;
		float adot = ax * d[0] + ay * d[1] + az * d[2];
		float nx = d[0] * c + (ay * d[2] - az * d[1]) * sn + ax * adot * oc;
		float ny = d[1] * c + (az * d[0] - ax * d[2]) * sn + ay * adot * oc;
		float nz = d[2] * c + (ax * d[1] - ay * d[0]) * sn + az * adot * oc;
		float nl = sqrtf(nx * nx + ny * ny + nz * nz);
		if (nl < 0.5f) return;
		d[0] = nx / nl; d[1] = ny / nl; d[2] = nz / nl;
	}

	static bool ComputeGunAim(TESObjectREFR* veh, const NiVector3* muzzle, float* out,
		float heading, const SceneQueries::Context& context)
	{
		//pc scene graph camera at +0xac; world transform at +0x68
		auto sceneGraph = *(SceneGraph**)0x11DEB7C;
		NiCamera* cam = sceneGraph ? sceneGraph->camera : nullptr;
		if (!cam || !veh) return false;
		const float* m = (const float*)&cam->m_transformWorld.rotate;
		const float* ct = &cam->m_transformWorld.translate.x;
		float fx = m[0], fy = m[3], fz = m[6];
		float fl = sqrtf(fx * fx + fy * fy + fz * fz);
		if (fl < 0.01f) return false;
		fx /= fl; fy /= fl; fz /= fl;
		//the reticle is dead centre, the camera ray IS the crosshair
		float tgtX = ct[0] + fx * 15000.0f;
		float tgtY = ct[1] + fy * 15000.0f;
		float tgtZ = ct[2] + fz * 15000.0f;
		UInt32 aimFi = VehicleFilterInfo(veh, 37);
		float frac = 1.0f;
		if (SceneQueries::ProbeRay(context,
			{ { ct[0], ct[1], ct[2] }, { tgtX, tgtY, tgtZ }, aimFi, true }, { &frac })
			&& frac > 0.001f && frac < 1.0f) {
			tgtX = ct[0] + fx * 15000.0f * frac;
			tgtY = ct[1] + fy * 15000.0f * frac;
			tgtZ = ct[2] + fz * 15000.0f * frac;
		}
		//the true muzzle kills the close-target divergence: aiming down from
		//altitude the target is near and an estimated muzzle bends the shot
		float mx = muzzle ? muzzle->x : veh->position.x + sinf(heading) * 550.0f;
		float my = muzzle ? muzzle->y : veh->position.y + cosf(heading) * 550.0f;
		float mz = muzzle ? muzzle->z : veh->position.z + 300.0f;
		float dx = tgtX - mx, dy = tgtY - my, dz = tgtZ - mz;
		float dl = sqrtf(dx * dx + dy * dy + dz * dz);
		if (dl < 1.0f) return false;
		out[0] = dx / dl; out[1] = dy / dl; out[2] = dz / dl;
		s_gunAimPoint = { tgtX, tgtY, tgtZ };
		return true;
	}

	bool CameraAim(TESObjectREFR* veh, const NiVector3* muzzle, float* out, float heading,
		const SceneQueries::Context& context)
	{
		return ComputeGunAim(veh, muzzle, out, heading, context);
	}

	static bool PlaneAimPoint(UInt32 hull, UInt32 gear, UInt32 filter, const NiVector3& from, NiVector3& to)
	{
		float fraction = 1;
		bool complete = false;
		bool hit = SceneQueries::ProbeRay({}, {from, to, filter, true, hull, gear},
			{&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete});
		if (!complete || !std::isfinite(fraction) || fraction < 0 || fraction > 1) return false;
		if (hit) to = {from.x + (to.x - from.x) * fraction, from.y + (to.y - from.y) * fraction,
					 from.z + (to.z - from.z) * fraction};
		return true;
	}

	static bool FixedWingAim(TESObjectREFR* veh, const Config& config)
	{
		auto* root = (NiAVObject*)GetVehicleNode(veh);
		NiFixedString key = NiFixedString::Intern("ProjectileNode");
		auto* node = root ? root->GetObjectByName(&key) : nullptr;
		s_barrelValid = s_gunAimValid = false;
		if (!node) return false;
		const auto& world = node->m_transformWorld;
		//the authored muzzle points +x; world rotation's first column includes pitch and bank
		float x = world.rotate.cr[0][0], y = world.rotate.cr[1][0], z = world.rotate.cr[2][0];
		float length = std::sqrt(x*x + y*y + z*z);
		if (!std::isfinite(length) || length < .01f || !std::isfinite(world.translate.x)
			|| !std::isfinite(world.translate.y) || !std::isfinite(world.translate.z)) return false;
		s_fixedWingOrigin = world.translate;
		s_barrelDir[0] = s_gunAim[0] = x / length;
		s_barrelDir[1] = s_gunAim[1] = y / length;
		s_barrelDir[2] = s_gunAim[2] = z / length;
		s_gunAimPoint = {world.translate.x + s_gunAim[0]*15000,
			world.translate.y + s_gunAim[1]*15000, world.translate.z + s_gunAim[2]*15000};
		if (Plane::AimHeld() && PlaneAim::Assisted(config.handlingPreset)) {
			using namespace PlaneDynamics;
			NiVector3 origin, direction;
			if (!CameraAimRay(origin, direction)) return false;
			float cameraLength = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
			if (!std::isfinite(cameraLength) || cameraLength < .01f) return false;
			direction = {direction.x / cameraLength, direction.y / cameraLength, direction.z / cameraLength};
			NiVector3 target{origin.x + direction.x * 15000, origin.y + direction.y * 15000, origin.z + direction.z * 15000};
			UInt32 hull = veh->refID, gear = PlaneGearCollision::ProxyID(hull), filter = VehicleFilterInfo(veh, 37);
			if (!PlaneAimPoint(hull, gear, filter, origin, target)) return false;
			NiVector3 offset{target.x - s_fixedWingOrigin.x, target.y - s_fixedWingOrigin.y, target.z - s_fixedWingOrigin.z};
			NiVector3 local(world.rotate.MultiplyVectorInv(offset.PS()));
			Vec clamped = PlaneAim::Direction({local.x, local.y, local.z}, config.handlingPreset);
			NiVector3 aimed(world.rotate.MultiplyVector(NiVector3(clamped.x, clamped.y, clamped.z).PS()));
			Vec shot{aimed.x, aimed.y, aimed.z};
			float size = std::sqrt(Dot(shot, shot));
			if (!Finite(shot) || size < .01f) return false;
			shot = Scale(shot, 1 / size);
			s_barrelDir[0] = s_gunAim[0] = shot.x;
			s_barrelDir[1] = s_gunAim[1] = shot.y;
			s_barrelDir[2] = s_gunAim[2] = shot.z;
			s_gunAimPoint = {s_fixedWingOrigin.x + shot.x * 15000, s_fixedWingOrigin.y + shot.y * 15000, s_fixedWingOrigin.z + shot.z * 15000};
			if (!PlaneAimPoint(hull, gear, filter, s_fixedWingOrigin, s_gunAimPoint)) return false;
		}
		s_barrelValid = s_gunAimValid = true;
		return true;
	}

	void Steer(TESObjectREFR* veh, float heading, float dt, const SceneQueries::Context& context)
	{
		if (MissileCamera::Active()) return;
		const Config* profile = ProfileForVehicle(veh);
		if (profile && profile->fixedWing) return;
		UInt8* root = GetVehicleNode(veh);
		//0x4aae30 searches the supplied root's controller palette before its tree
		UInt8* mn = root ? ((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)(root, "ProjectileNode") : nullptr;
		NiAVObject* node = (NiAVObject*)mn;
		s_gunAimValid = ComputeGunAim(veh,
			node ? &node->m_transformWorld.translate : nullptr, s_gunAim, heading, context);
		if (!s_gunAimValid || !node || !node->m_parent) return;
		if (s_gunRestRef != veh->refID) {
			s_gunRestRef = veh->refID;
			s_gunRestLocal = node->m_transformLocal.rotate;
			s_barrelValid = false;
		}
		float hx = sinf(heading), hy = cosf(heading);
		//chin turret: the barrel slews at a finite rate toward the reticle and can
		//never pass the arc edge, shots leave along the barrel not the crosshair
		if (!s_barrelValid) {
			s_barrelValid = true;
			s_barrelDir[0] = hx; s_barrelDir[1] = hy; s_barrelDir[2] = 0;
		}
		RotateToward(s_barrelDir, s_gunAim, 2.5f * dt);
		float nose[3] = { hx, hy, 0 };
		float ndot = s_barrelDir[0] * hx + s_barrelDir[1] * hy;
		float noseAng = acosf(ndot > 1.0f ? 1.0f : (ndot < -1.0f ? -1.0f : ndot));
		if (noseAng > 1.0472f) RotateToward(s_barrelDir, nose, noseAng - 1.0472f);	//60 deg arc
		float fx = s_barrelDir[0], fy = s_barrelDir[1], fz = s_barrelDir[2];
		float ax = hy * fz, ay = -hx * fz, az = hx * fy - hy * fx;
		float sl = sqrtf(ax * ax + ay * ay + az * az);
		float cw = hx * fx + hy * fy;
		if (sl <= 0.0005f) return;
		ax /= sl; ay /= sl; az /= sl;
		float t = 1.0f - cw;
		NiMatrix33 w;
		w.cr[0][0] = cw + ax * ax * t; w.cr[0][1] = ax * ay * t - az * sl; w.cr[0][2] = ax * az * t + ay * sl;
		w.cr[1][0] = ay * ax * t + az * sl; w.cr[1][1] = cw + ay * ay * t; w.cr[1][2] = ay * az * t - ax * sl;
		w.cr[2][0] = az * ax * t - ay * sl; w.cr[2][1] = az * ay * t + ax * sl; w.cr[2][2] = cw + az * az * t;
		const NiMatrix33& pw = node->m_parent->m_transformWorld.rotate;
		NiMatrix33 base, desired, pt;
		//0x43f8d0 keeps the native x87 out-result multiply; thiscall ret 8
		((void(__thiscall*)(const NiMatrix33*, NiMatrix33*, const NiMatrix33*))
			kAddr_MatrixMultiply)(&pw, &base, &s_gunRestLocal);
		((void(__thiscall*)(const NiMatrix33*, NiMatrix33*, const NiMatrix33*))
			kAddr_MatrixMultiply)(&w, &desired, &base);
		for (int r = 0; r < 3; r++)
			for (int col = 0; col < 3; col++)
				pt.cr[r][col] = pw.cr[col][r];
		((void(__thiscall*)(const NiMatrix33*, NiMatrix33*, const NiMatrix33*))
			kAddr_MatrixMultiply)(&pt, &node->m_transformLocal.rotate, &desired);
		UpdateSceneObject((UInt8*)node);
	}

	VertibirdHardpoints::Payload Payload(const Config& config)
	{
		return UsesRotorcraftPresentation(config) ? VertibirdHardpoints::Stores(config.vertibirdPayload)
			: config.nukeBay ? VertibirdHardpoints::kNuke : VertibirdHardpoints::kGuided;
	}

	bool PayloadFitted(const Config& config)
	{
		return config.missileLow || config.nukeBay;
	}

	int PayloadStores(VertibirdHardpoints::Payload payload, TESObjectREFR* holder)
	{
		UInt32 ammoID = VertibirdHardpoints::AmmoForm(payload);
		if (!ammoID) return -1;
		TESForm* ammo = LookupForm(ammoID);
		int count = ammo ? RefItemCount(holder, ammo) : 0;
		return count > 0 ? count : 0;
	}

	static UInt32 ShipPayloadWeapon(TESObjectREFR* veh, const Config& config,
		VertibirdHardpoints::Payload payload)
	{
		UInt32 low = payload == VertibirdHardpoints::kRockets ? VertibirdHardpoints::kRocketWeapon
			: payload == VertibirdHardpoints::kNuke ? VertibirdHardpoints::kNukeWeapon : config.missileLow;
		return SiblingFormID(veh, low);
	}

	bool Update(TESObjectREFR*& veh, PlayerCharacter*& pc, const Config& config,
		const Input& input, Sound& gunLoop, float& recoil)
	{
		static bool updating = false;
		if (updating) return true;
		updating = true;
		struct Reset { bool& busy; ~Reset() { busy = false; } } reset{updating};
		float dt = input.dt;
		//fixed forward gun, fires along the heading, fed from the vehicle's cargo ammo
		if (!input.aiDriving) {
			s_fireTimer -= dt;
			s_ammoMsgTimer -= dt;
		}
		//the vanilla ready control (7, r by default) splits like the holster does: a
		//hold stows or re-arms the gun, a tap toggles the thermal view where one is fitted.
		//a tractor beam owns r on its craft, the horn control defaults to the same key
		if (!input.aiDriving && input.mountPhase == 0 && !config.tractorBeam) {
			bool readyHeld = RideControls::Held(RideControls::Action::Reload) && !ConsoleIsOpen()
				&& !MissileCamera::Active();
			bool gunFitted = config.weaponLow && Persist(input.vehicleID, config).tier >= config.weaponTier
				&& !DriveByArmed(pc);
			if (readyHeld) {
				s_readyHold += dt;
				if (s_readyHold >= 0.4f && !s_readyLong) {
					s_readyLong = true;
					if (gunFitted) {
						s_gunStowed = !s_gunStowed;
						CornerMessage(s_gunStowed ? "The gun is stowed." : "The gun is armed.");
					}
				}
			}
			else {
				if (s_readyHold > 0 && !s_readyLong && config.thermalSight
					&& !MissileCamera::Active())
					ThermalView::Toggle(veh);
				s_readyHold = 0;
				s_readyLong = false;
			}
			ThermalView::Update(veh, s_gunAim, s_gunAimValid, dt);
		}
		if (!input.aiDriving && config.weaponLow && Persist(input.vehicleID, config).tier >= config.weaponTier
			&& !DriveByArmed(pc)) {
			OSInputGlobals* keys = OSInputGlobals::GetSingleton();
			bool fireHeld = !RaceWeapons::Blocked(pc) && !s_gunStowed && keys && RideControls::Held(RideControls::Action::Fire)
				&& !ConfigMenu::IsOpen() && !MissileCamera::Active() && !ConsoleIsOpen();
			if (config.fixedWing && !FixedWingAim(veh, config)) fireHeld = false;
			unsigned fixedShots = config.fixedWing ? WeaponCadence::Advance(s_fixedWingTimer, dt,
				config.gunInterval, fireHeld && input.mountPhase == 0) : 0;
			bool plasma = UsesRotorcraftPresentation(config)
				&& VertibirdHardpoints::Nose(config.vertibirdGun) == VertibirdHardpoints::kPlasma;
			bool wantLoop = !plasma && fireHeld && s_gunLoopFed && input.mountPhase == 0
				&& _stricmp(config.sndGunLoop, "none");
			if (wantLoop && gunLoop.soundKey == 0xFFFFFFFF)
				StartLoopFile(&gunLoop, config.sndGunLoop, 0);
			SetLoopVolDb(gunLoop, wantLoop ? -4.0f : -100.0f);
			unsigned shots = config.fixedWing ? fixedShots :
				(fireHeld && input.mountPhase == 0 && s_fireTimer <= 0 ? 1u : 0u);
			const UInt32 fittedWeapon = config.weaponLow;
			for (unsigned round = 0; round < shots; ++round) {
				if (round && (input.mountPhase != 0 || s_gunStowed || config.weaponLow != fittedWeapon
					|| DriveByArmed(pc) || ConfigMenu::IsOpen() || ConsoleIsOpen())) break;
				s_fireTimer = plasma ? 0.45f : config.gunInterval;
				TESForm* wf = LookupForm((plasma ? SharedVehicleForm(VertibirdHardpoints::kPlasmaWeapon) : SiblingFormID(veh, config.weaponLow)));
				if (wf && wf->typeID == kFormType_TESObjectWEAP) {
					s_gunLoopFed = true;	//the mounted gun feeds itself
					ShipWeapons::LaunchOptions options;
					options.payload = !plasma;
					if (config.fixedWing) {
						options.overrideOrigin = true;
						options.origin = {s_fixedWingOrigin.x,s_fixedWingOrigin.y,s_fixedWingOrigin.z};
					}
					MissileRideAccess::Token ride = MissileRideAccess::Capture(veh);
					ShipWeapons::Shot shot = FireAimedVehicleWeapon(veh, wf, s_barrelDir, s_barrelValid, plasma, 0, options);
					//projectile events can replace the ride even when native creation fails
					veh = MissileRideAccess::Resolve(ride);
					if (!veh) return false;
					pc = PlayerCharacter::GetSingleton();
					if (!pc) return false;
					if (shot.refID) {
						ThermalView::NoteFire(0.35f);
						if (plasma) PlayAttachedVehicleSound("Data\\Sound\\fx\\wpn\\pistolplasma\\fire_3d\\", 0.8f);
						else if (_stricmp(config.sndGunShot, "none")) PlayAttachedVehicleSound(config.sndGunShot, 0.8f);
						recoil -= plasma ? 3.0f : 1.5f;
					}
				}
			}
		}
		//missile pod on q: forward hemisphere when unlocked, one salvo per
		//cooldown. every refusal names itself on the pane and in the ear
		if (!input.aiDriving) s_missileTimer -= dt;
		bool mslKey = !input.aiDriving && RideControls::Held(RideControls::Action::Payload);
		bool mslPress = mslKey && !s_missileKeyPrev;
		if (!input.aiDriving) s_missileKeyPrev = mslKey;
		if (mslPress && !RaceWeapons::Blocked(pc) && PayloadFitted(config) && !ConsoleIsOpen() && !ConfigMenu::IsOpen() && !MissileCamera::Active()
			&& Persist(input.vehicleID, config).tier >= config.weaponTier && input.mountPhase == 0) {
			VertibirdHardpoints::Payload payload = Payload(config);
			const bool rack = payload == VertibirdHardpoints::kNuke && NuclearRack::Capacity(config);
			if (rack) {
				const auto telemetry = Plane::ReadHUD(input.vehicleID);
				if (!telemetry.valid || telemetry.grounded) {
					if (NuclearRack::Parked(telemetry)) return NuclearRack::Reload(veh, pc, config);
					DashboardRuntime::MissileCue("PARK", 1.5f);
					return true;
				}
			}
			float mhx = sinf(input.heading), mhy = cosf(input.heading);
			//the arc is a bearing test against the nose, 90 degrees either side. a near
			//vertical aim has no bearing worth testing and passes, the rockets steer
			float ahl = sqrtf(s_gunAim[0] * s_gunAim[0] + s_gunAim[1] * s_gunAim[1]);
			float bearingCos = ahl > 0.15f ? (s_gunAim[0] * mhx + s_gunAim[1] * mhy) / ahl : 1.0f;
			bool inArc = s_gunAimValid && bearingCos >= 0.0f;
			//a valid lock can command a target outside the free-aim arc
			float lockDir[3];
			bool locked = payload == VertibirdHardpoints::kGuided && ThermalView::LockAim(veh, lockDir);
			if (locked || payload == VertibirdHardpoints::kNuke) inArc = true;
			const char* refusal = nullptr;
			if (s_gunStowed) refusal = "STOW";
			else if (DriveByArmed(pc)) refusal = "GUN";
			else if (s_missileTimer > 0) refusal = "WAIT";
			else if (!inArc) refusal = "ARC";
			else if ((rack ? NuclearRack::Count(input.vehicleID, config) : PayloadStores(payload, pc)) == 0) refusal = "AMMO";
			else if (rack && (!std::isfinite(input.groundHeight) || input.groundHeight < 0)) refusal = "LOW";
			else if (VertibirdHardpoints::ReleaseTooLow(payload, input.groundHeight, config.nukeMinHeight)) refusal = "LOW";
			if (refusal) {
				//the wait is the countdown already on the pane, everything else flashes
				if (strcmp(refusal, "WAIT") == 0)
					PlayOneShotVol("Data\\Sound\\fx\\ui\\menu\\ui_menu_cancel.wav", kMissileDeniedGain);
				else {
					PlayOneShotVol("Data\\Sound\\fx\\drivables\\vertibird\\missile_denied.wav", kMissileDeniedGain);
					DashboardRuntime::MissileCue(refusal, 0.8f);
				}
				Log("missile refused: %s cooldown %.1f bearing %.2f aim %.2f/%.2f/%.2f valid %u",
					refusal, s_missileTimer, bearingCos, s_gunAim[0], s_gunAim[1], s_gunAim[2],
					s_gunAimValid ? 1u : 0);
			}
			else {
				TESForm* mw = LookupForm(ShipPayloadWeapon(veh, config, payload));
				if (mw && mw->typeID == kFormType_TESObjectWEAP) {
					float down[3] = { 0, 0, -1 };
					const float* selectedAim = payload == VertibirdHardpoints::kNuke ? down : locked ? lockDir : s_gunAim;
					float aim[3] = { selectedAim[0], selectedAim[1], selectedAim[2] };
					bool aimValid = payload == VertibirdHardpoints::kNuke || locked || s_gunAimValid;
					UInt32 targetID = locked ? ThermalView::LockTargetID() : 0;
					UInt32 weaponID = mw->refID, hullID = veh->refID;
					MissileRideAccess::Token ride = MissileRideAccess::Capture(veh);
					//reserve before native projectile events, including saves and recursive fire requests
					if (rack && !NuclearRack::Take(input.vehicleID, config)) return true;
					bool fired = MissileFlightRuntime::Fire(veh, mw, aim, aimValid, targetID, payload, rack);
					TESObjectREFR* current = MissileRideAccess::Resolve(ride);
					if (!current) return false;
					veh = current;
					pc = PlayerCharacter::GetSingleton();
					if (!pc) return false;
					if (fired) s_missileTimer = VertibirdHardpoints::Cooldown(payload);
					if (rack && !fired) NuclearRack::Refund(input.vehicleID, config);
					if (fired && aimValid) {
						MissileFlightRuntime::Queue(hullID, weaponID, targetID, payload, aim);
					}
				} else {
					DashboardRuntime::MissileCue("FAIL", 1.2f);
					Log("vertibird hardpoint unavailable: payload %u weapon %08X", payload, ShipPayloadWeapon(veh, config, payload));
				}
			}
		}
		return true;
	}

	void BeginPlayer() { s_gunStowed = false; s_gunLoopFed = true; s_fixedWingTimer = 0; s_barrelValid = false; }
	bool Stowed() { return s_gunStowed; }
	float MissileCooldown() { return s_missileTimer; }
	const NiVector3* AimPoint() { return s_gunAimValid ? &s_gunAimPoint : nullptr; }
}
