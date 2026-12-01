#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/HavokUnits.h"
#include "drivables/CoreState.h"
#include "drivables/TowJoint.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneApi.h"
#include "drivables/VehicleProfiles.h"
#include "dynamics/HavokBody.h"
#include "audio/CueApi.h"
#include <cmath>

namespace Drivables::TowJoint {
	constexpr float kVisualPinLimit = 40.0f;
	constexpr float kGravity = 9.81f * HavokBody::kMetresToGame;
	constexpr float kStandSeconds = 0.6f;
	constexpr float kStandFold = 1.5707963f;
	constexpr float kStopGain = 60.0f;
	constexpr float kBreakHold = 0.1f;
	constexpr float kVisualYawPinLimit = 30.0f;
	constexpr float kMaxDeltaV = 1000.0f;
	constexpr float kMountTeleport = 500.0f;
	constexpr float kTipProbe = 60.0f;
	constexpr float kTipGain = 400.0f;
	constexpr UInt32 kFunc_ApplyAngularImpulse = 0x9B0CF0;
	constexpr UInt32 kFunc_Activate = 0xC9C1D0;

	static float VelocityScale() { return HavokBody::kVelScale * s_hkImpScale; }

	void TrackMount(MountTrack& track, TESObjectREFR* ref, float dt)
	{
		Vec origin = {ref->position.x, ref->position.y, ref->position.z};
		float heading = ref->rotation.z;
		if (track.refID != ref->refID || !track.valid) {
			track = MountTrack();
			track.refID = ref->refID;
			track.valid = true;
		} else if (dt > 0) {
			Vec delta = Sub(origin, track.origin);
			float turn = heading - track.heading;
			while (turn > 3.1415927f) turn -= 6.2831853f;
			while (turn < -3.1415927f) turn += 6.2831853f;
			bool teleport = Length(delta) > kMountTeleport;
			track.velocity = teleport ? Vec() : Mul(delta, 1.0f / dt);
			//actor headings run clockwise from north, havok yaw counter-clockwise
			track.yawRate = teleport ? 0 : -turn / dt;
			if (teleport) Log("trailer: mount %08X moved %.0f in a frame, velocity dropped", ref->refID, Length(delta));
		}
		track.origin = origin;
		track.heading = heading;
		track.fresh = true;
	}

	static bool ResolveMount(TESObjectREFR* ref, Body& out, const MountTrack& track)
	{
		out = Body();
		//a disabled actor keeps its position but has left the world, a hull loses its 3d and fails to resolve
		if (!ref->parentCell || ref->IsDeleted() || ref->GetDisabled() || ((Actor*)ref)->GetDead()) return false;
		out.ref = ref;
		out.root = ref->GetNiNode_v();
		out.profile = ProfileForVehicle(ref);
		out.mount = true;
		float h = ref->rotation.z;
		if (!std::isfinite(h) || !std::isfinite(ref->position.x) || !std::isfinite(ref->position.y) || !std::isfinite(ref->position.z)) return false;
		out.pose = MountPose(ref->position.x, ref->position.y, ref->position.z, h);
		if (track.valid && track.refID == ref->refID) {
			out.velocity = track.velocity;
			out.angular = {0, 0, track.yawRate};
		}
		return true;
	}

	bool ResolveTug(UInt32 refID, Body& out, const MountTrack& track)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form) {
			out = Body();
			return false;
		}
		if ((form->typeID == kFormType_Character || form->typeID == kFormType_Creature)
			&& IsLivingMountActor((TESObjectREFR*)form))
			return ResolveMount((TESObjectREFR*)form, out, track);
		return Resolve(refID, out, true);
	}

	//physics = the hull root the engine publishes from the body, the frame the trailer's
	//visual pin is measured in
	bool Resolve(UInt32 refID, Body& out, bool visual)
	{
		out = Body();
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return false;
		TESObjectREFR* ref = (TESObjectREFR*)form;
		if (!ref->parentCell || ref->IsDeleted()) return false;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody(ref, &worldObj, &root);
		if (!body || !worldObj || !root) return false;
		out.ref = ref;
		out.body = (hkpRigidBody*)body;
		out.worldObj = worldObj;
		out.root = root;
		out.profile = ProfileForVehicle(ref);
		//the hull and ball meshes hang off RotControl, which the chassis presentation tilts
		//and lifts, so the coupling points follow that node rather than the physics root
		NiAVObject* frame = visual ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, "RotControl") : nullptr;
		if (!frame) frame = root;
		const float* rows = &frame->m_transformWorld.rotate.cr[0][0];
		for (int i = 0; i < 9; i++) {
			if (!std::isfinite(rows[i])) return false;
			out.pose.m[i / 3][i % 3] = rows[i];
		}
		out.pose.origin = {frame->m_transformWorld.translate.x, frame->m_transformWorld.translate.y,
			frame->m_transformWorld.translate.z};
		float massInv = out.body->motion.bodyMassInv;
		out.dynamic = out.body->motion.type != hkpMotion::kMotionType_KeyframedRigid
			&& out.body->motion.type != hkpMotion::kMotionType_FixedRigid && massInv > 0;
		out.mass = massInv > 0 ? 1.0f / massInv : 0;
		float scale = VelocityScale();
		const hkVector4& lv = out.body->motion.linVelocity;
		const hkVector4& av = out.body->motion.angVelocity;
		out.velocity = {lv.x / scale, lv.y / scale, lv.z / scale};
		out.angular = {av.x, av.y, av.z};
		return true;
	}

	Vec CouplerLocal(const Config& c) { return {c.trailerCouplerX, 0, c.trailerCouplerZ}; }

	static Vec AxleLocal(const Config& c) { return {0, 0, c.trailerWheelRadius}; }

	Vec CentreLocal(const Config& c) { return {c.trailerCoMX, 0, c.trailerCoMZ}; }

	Vec HitchLocal(const Config& c) { return {c.hitchX, 0, c.hitchZ}; }

	//velocity of a body point: linear plus angular about the authored centre of mass
	Vec PointVelocity(const Body& b, const Vec& point, const Vec& centreLocal)
	{
		Vec r = Sub(point, b.pose.Point(centreLocal));
		return Add(b.velocity, Cross(b.angular, r));
	}

	//effective mass of a body at a point along a direction, the point impulse that gives
	//the point a velocity change along n in one step
	static float EffectiveMass(const Body& b, const Vec& rWorld, const Vec& n)
	{
		if (b.mass <= 0) return 0;
		Vec rl = b.pose.ToLocal(rWorld), nl = b.pose.ToLocal(n);
		Vec c = Cross(rl, nl);
		const NiVector3& invI = b.body->motion.inertia;
		float rotational = (c.x * c.x * invI.x + c.y * c.y * invI.y + c.z * c.z * invI.z) / (HavokUnits::kGameUnitsPerPosition * HavokUnits::kGameUnitsPerPosition);
		float inverse = 1.0f / b.mass + rotational;
		return inverse > 0 ? 1.0f / inverse : 0;
	}

	//impulse at a body point: linear through the wrapper plus the lever about the centre
	void PointImpulse(const Body& b, const Vec& rWorld, const Vec& impulseGu, bool lever)
	{
		float scale = VelocityScale();
		__declspec(align(16)) float linear[4] = {impulseGu.x * scale, impulseGu.y * scale, impulseGu.z * scale, 0};
		ThisCall<void>(kFunc_Activate, b.body);
		ThisCall<void>(kFunc_ApplyLinearImpulse, b.worldObj, &linear);
		if (!lever) return;
		Vec torque = Cross(Mul(rWorld, 1.0f / HavokUnits::kGameUnitsPerPosition), Mul(impulseGu, scale));
		__declspec(align(16)) float angular[4] = {torque.x, torque.y, torque.z, 0};
		ThisCall<void>(kFunc_ApplyAngularImpulse, b.worldObj, &angular);
	}

	static void AngularImpulse(const Body& b, const Vec& deltaOmegaWorld)
	{
		Vec local = b.pose.ToLocal(deltaOmegaWorld);
		const NiVector3& invI = b.body->motion.inertia;
		Vec torqueLocal = {invI.x > 1e-12f ? local.x / invI.x : 0, invI.y > 1e-12f ? local.y / invI.y : 0,
			invI.z > 1e-12f ? local.z / invI.z : 0};
		Vec world = {b.pose.m[0][0] * torqueLocal.x + b.pose.m[0][1] * torqueLocal.y + b.pose.m[0][2] * torqueLocal.z,
			b.pose.m[1][0] * torqueLocal.x + b.pose.m[1][1] * torqueLocal.y + b.pose.m[1][2] * torqueLocal.z,
			b.pose.m[2][0] * torqueLocal.x + b.pose.m[2][1] * torqueLocal.y + b.pose.m[2][2] * torqueLocal.z};
		__declspec(align(16)) float angular[4] = {world.x, world.y, world.z, 0};
		ThisCall<void>(kFunc_ApplyAngularImpulse, b.worldObj, &angular);
	}

	float Yaw(const Vec& from, const Vec& to)
	{
		return atan2f(from.x * to.y - from.y * to.x, from.x * to.x + from.y * to.y);
	}

	static float Elevation(const Vec& forward) { return asinf(fmaxf(-1.0f, fminf(1.0f, forward.z))); }

	static float Roll(const Pose& p)
	{
		Vec left = p.Axis(1), up = p.Axis(2);
		return atan2f(left.z, up.z);
	}

	NiAVObject* Child(NiAVObject* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, name) : nullptr;
	}

	static void RotateY(NiAVObject* node, float angle)
	{
		if (!node) return;
		float c = cosf(angle), s = sinf(angle);
		float (&m)[3][3] = node->m_transformLocal.rotate.cr;
		m[0][0] = c;
		m[0][1] = 0;
		m[0][2] = s;
		m[1][0] = 0;
		m[1][1] = 1;
		m[1][2] = 0;
		m[2][0] = -s;
		m[2][1] = 0;
		m[2][2] = c;
		UpdateSceneObject((UInt8*)node);
	}

	void LogBody(const char* tag, const Body& b)
	{
		UInt8* raw = (UInt8*)b.body;
		Log("trailer: %s %08X motion %u massInv %.6f pWorld %p layer %02X group %04X island %08X friction %.2f bucket %s",
			tag, b.ref->refID, b.body->motion.type, b.body->motion.bodyMassInv, b.body->pWorld,
			raw[0x2C] & 0x7F, *(UInt16*)(raw + 0x2E), *(UInt32*)(raw + 0xCC), b.body->friction,
			b.root->m_parent && b.ref->parentCell
					&& b.root->m_parent == ThisCall<NiNode*>(0x5497A0, b.ref->parentCell)
				? "dynamic"
				: "static");
	}

	void PlayClunk(const Body& trailer)
	{
		NiVector3 at = {trailer.pose.origin.x, trailer.pose.origin.y, trailer.pose.origin.z};
		PlayOneShotVol("Data\\Sound\\fx\\drivables\\foley\\knocks\\flatbed\\heavy_mercedes_a.wav", 0.9f, &at);
	}

	//a critically damped spring between the tug's hitch point and the trailer's coupler, applied
	//as a point impulse on the trailer and its reaction on the tug, with soft stops at the
	//authored travel limits
	Outcome UpdateJoint(Coupling& joint, Body& tug, Body& trailer, float dt, bool driving, float brake)
	{
		const Config& g = s_cfgGlobal;
		const Config& tc = *trailer.profile;
		const Config& vc = *tug.profile;
		Vec hitch = tug.pose.Point(HitchLocal(vc));
		Vec coupler = trailer.pose.Point(CouplerLocal(tc));
		Vec centre = trailer.pose.Point(CentreLocal(tc));
		Vec gap = Sub(hitch, coupler);
		joint.visualGap = gap;
		joint.visualGapValid = true;
		//a parked hull reads zero, a driven hull its body, a mount its tracked motion
		Vec hitchVel = tug.velocity;
		Vec couplerVel = PointVelocity(trailer, coupler, CentreLocal(tc));
		Vec relative = Sub(hitchVel, couplerVel);
		float k = g.hitchStiffness, c = 2.0f * sqrtf(fmaxf(k, 0));
		Vec accel = Add(Mul(gap, k), Mul(relative, c));
		Vec deltaV = Mul(accel, dt);
		float deltaMag = Length(deltaV);
		if (deltaMag > kMaxDeltaV) {
			deltaV = Mul(deltaV, kMaxDeltaV / deltaMag);
			deltaMag = kMaxDeltaV;
		}
		Vec n = deltaMag > 1e-6f ? Mul(deltaV, 1.0f / deltaMag) : Vec();
		Vec r = Sub(coupler, centre);
		float effective = EffectiveMass(trailer, r, n);
		float force = dt > 0 ? effective * deltaMag / HavokBody::kMetresToGame / dt : 0;
		if (force > g.hitchBreak) {
			joint.breakTime += dt;
			if (joint.breakTime >= kBreakHold) {
				Log("trailer: hitch load %.0f N over %.0f N for %.2f s", force, g.hitchBreak, joint.breakTime);
				return Outcome::Snapped;
			}
			deltaV = Mul(deltaV, g.hitchBreak / force);
			deltaMag *= g.hitchBreak / force;
		} else joint.breakTime = 0;
		Vec impulse = Mul(deltaV, effective);
		PointImpulse(trailer, r, impulse, true);
		if (driving && tug.dynamic && tug.mass > 0)
			PointImpulse(tug, Vec(), Mul(impulse, -g.hitchMassRatio), false);

		//travel at the coupling, soft stop torque past the yaw limit
		Vec tugFwd = tug.pose.Axis(0), trFwd = trailer.pose.Axis(0);
		float yaw = Yaw(tugFwd, trFwd) * kDegrees;
		float pitch = (Elevation(trFwd) - Elevation(tugFwd)) * kDegrees;
		float roll = (Roll(trailer.pose) - Roll(tug.pose)) * kDegrees;
		float yawOver = fabsf(yaw) - tc.trailerYawLimit;
		float stopTorque = 0;
		joint.visualYaw = 0;
		if (yawOver > 0) {
			if (tc.trailerYawBreak > 0 && yawOver > tc.trailerYawBreak) {
				Log("trailer: yaw %.1f past limit %.1f by more than %.0f", yaw, tc.trailerYawLimit, tc.trailerYawBreak);
				return Outcome::Jackknifed;
			}
			float relYawRate = trailer.angular.z - tug.angular.z;
			float sign = yaw > 0 ? 1.0f : -1.0f;
			joint.visualYaw = -sign * fminf(yawOver, kVisualYawPinLimit) / kDegrees;
			float alpha = -sign * kStopGain * yawOver / kDegrees - 2.0f * sqrtf(kStopGain) * relYawRate;
			stopTorque = alpha;
			AngularImpulse(trailer, {0, 0, alpha * dt});
			if (driving && tug.dynamic) AngularImpulse(tug, {0, 0, -alpha * dt * g.hitchMassRatio});
		}
		//upright spring about the trailer's own forward axis
		if (tc.trailerUpright > 0) {
			float trailerRoll = Roll(trailer.pose);
			float rollRate = Dot(trailer.angular, trFwd);
			float alpha = -tc.trailerUpright * 10.0f * trailerRoll - tc.trailerUpright * 3.0f * rollRate;
			AngularImpulse(trailer, Mul(trFwd, alpha * dt));
		}

		//axle law: the tyre hulls run friction free, the axle point loses its lateral
		//velocity up to the friction the axle load allows, rolls against a small drag
		//and brakes with the tug
		Vec axle = trailer.pose.Point(AxleLocal(tc));
		Vec axleVel = PointVelocity(trailer, axle, CentreLocal(tc));
		Vec left = trailer.pose.Axis(1);
		Vec fwdFlat = {trFwd.x, trFwd.y, 0};
		float fwdLen = Length(fwdFlat);
		if (fwdLen > 1e-4f) fwdFlat = Mul(fwdFlat, 1.0f / fwdLen);
		float lateral = Dot(axleVel, left);
		float forward = Dot(axleVel, fwdFlat);
		float share = tc.trailerCouplerX > 1.0f ? (tc.trailerCouplerX - tc.trailerCoMX) / tc.trailerCouplerX : 1.0f;
		float gripCap = tc.trailerGrip * kGravity * share * dt;
		float lateralKill = fmaxf(-gripCap, fminf(gripCap, -lateral));
		float drag = fminf(fabsf(forward), tc.trailerRollingResistance * kGravity * dt);
		float brakeCap = fminf(fabsf(forward), brake * tc.trailerBrake * tc.trailerGrip * kGravity * share * dt);
		float forwardKill = forward > 0 ? -(drag + brakeCap) : (drag + brakeCap);
		Vec axleDelta = Add(Mul(left, lateralKill), Mul(fwdFlat, forwardKill));
		Vec rAxle = Sub(axle, centre);
		Vec axleN = Length(axleDelta) > 1e-6f ? Mul(axleDelta, 1.0f / Length(axleDelta)) : Vec();
		float axleMass = EffectiveMass(trailer, rAxle, axleN);
		PointImpulse(trailer, rAxle, Mul(axleDelta, axleMass), true);

		joint.telemetry -= dt;
		UInt32 level = g.trailerLog;
		if (level >= 2 || (level >= 1 && joint.telemetry <= 0)) {
			joint.telemetry = 1.0f;
			Log("trailer: tow %08X gap %.1f/%.1f/%.1f force %.0f N cap %.0f yaw %.1f pitch %.1f roll %.1f speed %.2f tug %.2f"
				" lat %.2f fwd %.2f grip %.0f/%.0f drag %.1f brake %.2f stop %.1f stand %.2f motion %u %s",
				trailer.ref->refID, gap.x, gap.y, gap.z, force, g.hitchBreak, yaw, pitch, roll,
				Length(trailer.velocity) / HavokBody::kMetresToGame, Length(tug.velocity) / HavokBody::kMetresToGame,
				lateral / HavokBody::kMetresToGame, forward / HavokBody::kMetresToGame,
				fabsf(lateralKill) * axleMass / HavokBody::kMetresToGame / fmaxf(dt, 1e-4f),
				tc.trailerGrip * kGravity * share * trailer.mass / HavokBody::kMetresToGame,
				drag / fmaxf(dt, 1e-4f), brake, stopTorque, joint.fold, trailer.body->motion.type,
				driving ? "driving" : "parked");
		}
		return Outcome::Held;
	}

	//the drawn trailer sits on the ball whatever the joint's residual: RotControl carries the
	//physics gap as a local offset and turns the hull back inside its yaw travel about the
	//coupler, the physics root stays where the body is
	void PinVisual(const Body& trailer, const Vec& gapWorld, bool valid, float yaw)
	{
		NiAVObject* control = Child(trailer.root, "RotControl");
		if (!control) return;
		Vec local = valid ? trailer.pose.ToLocal(gapWorld) : Vec();
		float length = Length(local);
		if (length > kVisualPinLimit) local = Mul(local, kVisualPinLimit / length);
		if (!valid) yaw = 0;
		float c = cosf(yaw), s = sinf(yaw);
		Vec coupler = trailer.profile ? CouplerLocal(*trailer.profile) : Vec();
		Vec turned = {c * coupler.x - s * coupler.y, s * coupler.x + c * coupler.y, coupler.z};
		local = Add(local, Sub(coupler, turned));
		NiVector3& t = control->m_transformLocal.translate;
		float (&m)[3][3] = control->m_transformLocal.rotate.cr;
		if (t.x == local.x && t.y == local.y && t.z == local.z && m[0][0] == c && m[1][0] == s) return;
		t.x = local.x;
		t.y = local.y;
		t.z = local.z;
		m[0][0] = c;
		m[0][1] = -s;
		m[0][2] = 0;
		m[1][0] = s;
		m[1][1] = c;
		m[1][2] = 0;
		m[2][0] = 0;
		m[2][1] = 0;
		m[2][2] = 1;
		UpdateSceneObject((UInt8*)control);
	}

	//shafts rest on their tips: each tip below the ground under it takes an upward
	//impulse, so a dropped cart settles nose down onto its shaft ends
	void RestOnTips(Body& body, float dt)
	{
		const Config& tc = *body.profile;
		if (!(tc.trailerTipX > 0)) return;
		Vec up = {0, 0, 1};
		UInt32 filter = VehicleFilterInfo(body.ref, 37);
		for (int side = -1; side <= 1; side += 2) {
			Vec tip = body.pose.Point({tc.trailerTipX, tc.trailerTipY * side, tc.trailerTipZ});
			float groundZ = 0;
			if (!ProbeGround(tip.x, tip.y, tip.z + kTipProbe, filter, &groundZ, nullptr, nullptr, body.ref, nullptr)
				|| !std::isfinite(groundZ)) continue;
			float sink = groundZ - tip.z;
			if (sink <= 0) continue;
			Vec r = Sub(tip, body.pose.Point(CentreLocal(tc)));
			float vz = PointVelocity(body, tip, CentreLocal(tc)).z;
			float deltaV = (kTipGain * sink - 2.0f * sqrtf(kTipGain) * vz) * dt;
			if (deltaV <= 0) continue;
			float mass = EffectiveMass(body, r, up);
			PointImpulse(body, r, Mul(up, deltaV * mass), true);
			if (s_cfgGlobal.trailerLog >= 2)
				Log("trailer: tip %08X side %d sink %.1f vz %.1f dv %.1f", body.ref->refID, side, sink, vz, deltaV);
		}
	}

	void PresentWheels(Body& trailer, float dt, float& spin)
	{
		const Config& tc = *trailer.profile;
		Vec axle = trailer.pose.Point(AxleLocal(tc));
		Vec axleVel = PointVelocity(trailer, axle, CentreLocal(tc));
		float forward = Dot(axleVel, trailer.pose.Axis(0));
		if (tc.trailerWheelRadius > 1.0f) spin += forward / tc.trailerWheelRadius * dt;
		if (spin > 6.2831853f) spin -= 6.2831853f;
		if (spin < 0) spin += 6.2831853f;
		RotateY(Child(trailer.root, "WheelRL"), spin);
		RotateY(Child(trailer.root, "WheelRR"), spin);
	}

	void PresentStand(NiAVObject* root, float fold)
	{
		RotateY(Child(root, "Stand"), fold * kStandFold);
	}

	void AnimateStand(float& fold, bool up, float dt, UInt32 refID)
	{
		float target = up ? 1.0f : 0;
		if (fold == target) return;
		float step = dt / kStandSeconds;
		float before = fold;
		fold = fold < target ? fminf(target, fold + step) : fmaxf(target, fold - step);
		if (fold == target) Log("trailer: stand %08X %s", refID, up ? "folded" : "down");
		(void)before;
	}

	float DrawnWeight(const Body& tug, const Body& trailer)
	{
		if (!tug.mount || !trailer.profile) return 0;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		bool hardcore = player && player->isHardcore == 1;
		float cargo = (float)ThisCall<double>(0x577250, trailer.ref, hardcore);
		return trailer.profile->mass / 0.45359237f + (std::isfinite(cargo) ? cargo : 0);
	}

	void ParkingBrake(Body& body, float dt)
	{
		const Config& tc = *body.profile;
		Vec flat = {body.velocity.x, body.velocity.y, 0};
		float speed = Length(flat);
		float cap = tc.trailerGrip * kGravity * dt;
		if (speed > 1e-3f) {
			Vec delta = Mul(flat, -fminf(speed, cap) / speed);
			PointImpulse(body, Vec(), Mul(delta, body.mass), false);
		}
	}
}
