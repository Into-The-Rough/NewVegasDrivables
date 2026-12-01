#pragma once

//canonical parked-vehicle pose: the physical shell transform is the only authority and every
//visible output is projected out of it. pure math, so the harness compiles it standalone.
//
//conventions match HavokBody.h: row-major 9-float world rotation with world = M * local, so
//local axes are the columns. shell local x forward, y left, z up. model local x right,
//y forward, z up.

#include "HavokBody.h"

#include <cmath>
#include <cstdint>

namespace CanonicalPose
{
	struct Vec3 { float x = 0, y = 0, z = 0; };

	struct RigidPose
	{
		Vec3 position;
		HavokBody::Rotation rotation;
	};

	enum SupportMode : uint8_t { kSupport_Wheels = 0, kSupport_Body = 1 };

	struct PoseV3
	{
		RigidPose shell;
		Vec3 modelOffsetInShell;
		Vec3 actorAnchorInShell;
		Vec3 supportNormalInShell;
		float supportPlaneOffsetInShell = 0;
		float wheelLocalZ[6] = {};
		uint8_t wheelMask = 0;
		uint8_t supportMode = kSupport_Wheels;
		uint16_t flags = 0;
		uint32_t geometrySignature = 0;
	};

	enum Outcome { kPass, kFail, kUnmeasurable };

	inline bool FiniteVec3(const Vec3& v)
	{
		return HavokBody::Finite(v.x) && HavokBody::Finite(v.y) && HavokBody::Finite(v.z);
	}

	inline bool FiniteRotation(const HavokBody::Rotation& q)
	{
		return HavokBody::Finite(q.x) && HavokBody::Finite(q.y)
			&& HavokBody::Finite(q.z) && HavokBody::Finite(q.w);
	}

	inline float MaxAbs(const Vec3& v)
	{
		float ax = std::fabs(v.x), ay = std::fabs(v.y), az = std::fabs(v.z);
		float m = ax > ay ? ax : ay;
		return m > az ? m : az;
	}

	//BodyMatrixFromLean with an identity lean is the shipped binding, and it takes shell
	//column 0 from model column 1 and shell column 1 from the negated model column 0
	inline void ShellFromModelMatrix(const float* model9, float* shell9)
	{
		float t[9];
		for (int r = 0; r < 3; r++) {
			t[r * 3] = model9[r * 3 + 1];
			t[r * 3 + 1] = -model9[r * 3];
			t[r * 3 + 2] = model9[r * 3 + 2];
		}
		for (int i = 0; i < 9; i++) shell9[i] = t[i];
	}

	inline void ModelFromShellMatrix(const float* shell9, float* model9)
	{
		float t[9];
		for (int r = 0; r < 3; r++) {
			t[r * 3] = -shell9[r * 3 + 1];
			t[r * 3 + 1] = shell9[r * 3];
			t[r * 3 + 2] = shell9[r * 3 + 2];
		}
		for (int i = 0; i < 9; i++) model9[i] = t[i];
	}

	inline Vec3 RotateByQuat(const HavokBody::Rotation& q, const Vec3& v)
	{
		float tx = 2.0f * (q.y * v.z - q.z * v.y);
		float ty = 2.0f * (q.z * v.x - q.x * v.z);
		float tz = 2.0f * (q.x * v.y - q.y * v.x);
		Vec3 out;
		out.x = v.x + q.w * tx + q.y * tz - q.z * ty;
		out.y = v.y + q.w * ty + q.z * tx - q.x * tz;
		out.z = v.z + q.w * tz + q.x * ty - q.y * tx;
		return out;
	}

	inline Vec3 RotateByQuatInverse(const HavokBody::Rotation& q, const Vec3& v)
	{
		HavokBody::Rotation c;
		c.x = -q.x; c.y = -q.y; c.z = -q.z; c.w = q.w;
		return RotateByQuat(c, v);
	}

	inline Vec3 WorldFromShell(const RigidPose& shell, const Vec3& local)
	{
		Vec3 r = RotateByQuat(shell.rotation, local);
		r.x += shell.position.x;
		r.y += shell.position.y;
		r.z += shell.position.z;
		return r;
	}

	inline Vec3 ShellFromWorld(const RigidPose& shell, const Vec3& world)
	{
		Vec3 d;
		d.x = world.x - shell.position.x;
		d.y = world.y - shell.position.y;
		d.z = world.z - shell.position.z;
		return RotateByQuatInverse(shell.rotation, d);
	}

	inline float HeadingFromShell(const HavokBody::Rotation& q)
	{
		float m[9];
		HavokBody::MatrixFromRotation(q, m);
		return HavokBody::FrameFromMatrix(m).heading;
	}

	inline Vec3 ChassisWorldFromShell(const RigidPose& shell, const Vec3& modelOffsetInShell)
	{
		return WorldFromShell(shell, modelOffsetInShell);
	}

	//walker-authority synthesis: the presented chassis is the only evidence, so run the
	//projection backwards through the fixed binding
	inline RigidPose ShellFromPresentation(const float* chassisWorld9,
		const Vec3& chassisWorldPos, const Vec3& modelOffsetInShell)
	{
		RigidPose shell;
		float shell9[9];
		ShellFromModelMatrix(chassisWorld9, shell9);
		shell.rotation = HavokBody::RotationFromMatrix(shell9);
		Vec3 arm = RotateByQuat(shell.rotation, modelOffsetInShell);
		shell.position.x = chassisWorldPos.x - arm.x;
		shell.position.y = chassisWorldPos.y - arm.y;
		shell.position.z = chassisWorldPos.z - arm.z;
		return shell;
	}

	//least-squares fit through the contact evidence, kept in shell space so the plane travels
	//with the shell when the pose is rebuilt
	inline bool SupportPlaneInShell(const RigidPose& shell, const Vec3* worldPoints, int count,
		Vec3& normalInShell, float& offsetInShell)
	{
		if (!worldPoints || count < 3) return false;
		if (!FiniteVec3(shell.position) || !FiniteRotation(shell.rotation)) return false;
		for (int i = 0; i < count; i++)
			if (!FiniteVec3(worldPoints[i])) return false;
		Vec3 centre;
		for (int i = 0; i < count; i++) {
			Vec3 p = ShellFromWorld(shell, worldPoints[i]);
			centre.x += p.x; centre.y += p.y; centre.z += p.z;
		}
		float inv = 1.0f / (float)count;
		centre.x *= inv; centre.y *= inv; centre.z *= inv;
		float xx = 0, xy = 0, xz = 0, yy = 0, yz = 0, zz = 0;
		for (int i = 0; i < count; i++) {
			Vec3 p = ShellFromWorld(shell, worldPoints[i]);
			float dx = p.x - centre.x, dy = p.y - centre.y, dz = p.z - centre.z;
			xx += dx * dx; xy += dx * dy; xz += dx * dz;
			yy += dy * dy; yz += dy * dz; zz += dz * dz;
		}
		float trace = xx + yy + zz;
		if (!HavokBody::Finite(trace) || trace <= 0) return false;
		float detX = yy * zz - yz * yz;
		float detY = xx * zz - xz * xz;
		float detZ = xx * yy - xy * xy;
		//a collinear or coincident set leaves every cofactor at the noise floor of the spread
		float floorDet = 1.0e-6f * trace * trace;
		Vec3 n;
		if (detX >= detY && detX >= detZ) {
			if (!(detX > floorDet)) return false;
			n.x = detX; n.y = xz * yz - xy * zz; n.z = xy * yz - xz * yy;
		}
		else if (detY >= detZ) {
			if (!(detY > floorDet)) return false;
			n.x = xz * yz - xy * zz; n.y = detY; n.z = xy * xz - yz * xx;
		}
		else {
			if (!(detZ > floorDet)) return false;
			n.x = xy * yz - xz * yy; n.y = xy * xz - yz * xx; n.z = detZ;
		}
		float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
		if (!HavokBody::Finite(len) || len <= 0) return false;
		n.x /= len; n.y /= len; n.z /= len;
		bool flip = n.z < 0 || (n.z == 0 && (n.x < 0 || (n.x == 0 && n.y < 0)));
		if (flip) { n.x = -n.x; n.y = -n.y; n.z = -n.z; }
		float offset = n.x * centre.x + n.y * centre.y + n.z * centre.z;
		if (!FiniteVec3(n) || !HavokBody::Finite(offset)) return false;
		normalInShell = n;
		offsetInShell = offset;
		return true;
	}

	inline float SupportClearance(const Vec3& normalInShell, float offsetInShell,
		const Vec3& pointInShell)
	{
		return normalInShell.x * pointInShell.x + normalInShell.y * pointInShell.y
			+ normalInShell.z * pointInShell.z - offsetInShell;
	}

	struct GeometryInputs
	{
		uint32_t baseFormLow = 0, proxyLow = 0, parkedProxyLow = 0;
		float frontDistance = 0, rearDistance = 0, halfTrack = 0;
		float wheelRadF = 0, wheelRadR = 0, restLenF = 0, restLenR = 0;
		float travelF = 0, travelR = 0;
		uint32_t tandemRear = 0, assetRevision = 0, bindingRevision = 0;
	};

	inline uint32_t HashWord(uint32_t hash, uint32_t value)
	{
		for (int i = 0; i < 4; i++) {
			hash ^= (value >> (i * 8)) & 0xFF;
			hash *= 16777619u;
		}
		return hash;
	}

	//centimetre quantisation so ini rounding and float wobble cannot invalidate a saved pose
	inline int32_t QuantiseCenti(float v)
	{
		if (!HavokBody::Finite(v)) return 0;
		float scaled = v * 100.0f;
		if (scaled > 2.0e9f) scaled = 2.0e9f;
		else if (scaled < -2.0e9f) scaled = -2.0e9f;
		return (int32_t)std::lroundf(scaled);
	}

	inline uint32_t GeometrySignature(const GeometryInputs& in)
	{
		uint32_t h = 2166136261u;
		h = HashWord(h, in.baseFormLow);
		h = HashWord(h, in.proxyLow);
		h = HashWord(h, in.parkedProxyLow);
		h = HashWord(h, (uint32_t)QuantiseCenti(in.frontDistance));
		h = HashWord(h, (uint32_t)QuantiseCenti(in.rearDistance));
		h = HashWord(h, (uint32_t)QuantiseCenti(in.halfTrack));
		h = HashWord(h, (uint32_t)QuantiseCenti(in.wheelRadF));
		h = HashWord(h, (uint32_t)QuantiseCenti(in.wheelRadR));
		h = HashWord(h, (uint32_t)QuantiseCenti(in.restLenF));
		h = HashWord(h, (uint32_t)QuantiseCenti(in.restLenR));
		h = HashWord(h, (uint32_t)QuantiseCenti(in.travelF));
		h = HashWord(h, (uint32_t)QuantiseCenti(in.travelR));
		h = HashWord(h, in.tandemRear);
		h = HashWord(h, in.assetRevision);
		h = HashWord(h, in.bindingRevision);
		return h;
	}

	inline Outcome ValidateFinite(const PoseV3& pose)
	{
		if (!FiniteVec3(pose.shell.position) || !FiniteRotation(pose.shell.rotation)
			|| !FiniteVec3(pose.modelOffsetInShell) || !FiniteVec3(pose.actorAnchorInShell)
			|| !FiniteVec3(pose.supportNormalInShell)
			|| !HavokBody::Finite(pose.supportPlaneOffsetInShell))
			return kFail;
		for (int w = 0; w < 6; w++)
			if (!HavokBody::Finite(pose.wheelLocalZ[w])) return kFail;
		const HavokBody::Rotation& q = pose.shell.rotation;
		float norm = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
		if (norm < 0.8f || norm > 1.2f) return kFail;
		if (MaxAbs(pose.shell.position) > 1.0e8f) return kFail;
		if (MaxAbs(pose.modelOffsetInShell) > 5000.0f) return kFail;
		if (MaxAbs(pose.actorAnchorInShell) > 5000.0f) return kFail;
		if (pose.supportMode > kSupport_Body) return kFail;
		if (pose.supportMode == kSupport_Body) {
			const Vec3& n = pose.supportNormalInShell;
			float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
			if (std::fabs(len - 1.0f) > 0.01f) return kFail;
		}
		return kPass;
	}

	//a missing measurement defers, but a wheel that is genuinely out of tolerance rejects
	//outright, so no amount of cold-world evidence can be traded for an accepted pose
	inline Outcome ValidateWheelClearance(const float* clearance, const bool* measured,
		uint8_t wheelMask, float tolerance)
	{
		if (!clearance || !measured) return kFail;
		if (!HavokBody::Finite(tolerance) || tolerance < 0) return kFail;
		uint8_t mask = wheelMask & 0x3F;
		if (!mask) return kFail;
		bool defer = false;
		for (int w = 0; w < 6; w++) {
			if (!(mask & (1 << w))) continue;
			if (!measured[w]) { defer = true; continue; }
			if (!HavokBody::Finite(clearance[w])) return kFail;
			if (std::fabs(clearance[w]) > tolerance) return kFail;
		}
		return defer ? kUnmeasurable : kPass;
	}

	inline Outcome ValidateSupportMode(const PoseV3& pose, float capsuleSupportExtent)
	{
		if (pose.supportMode == kSupport_Wheels) return kPass;
		if (pose.supportMode > kSupport_Body) return kFail;
		if (!HavokBody::Finite(capsuleSupportExtent)) return kFail;
		if (!FiniteVec3(pose.supportNormalInShell) || !FiniteVec3(pose.actorAnchorInShell)
			|| !HavokBody::Finite(pose.supportPlaneOffsetInShell))
			return kFail;
		float clearance = SupportClearance(pose.supportNormalInShell,
			pose.supportPlaneOffsetInShell, pose.actorAnchorInShell);
		if (!HavokBody::Finite(clearance)) return kFail;
		return clearance >= capsuleSupportExtent ? kPass : kFail;
	}

	struct Tolerances
	{
		float anchor = 4.0f;	//apply-verify: actor error against its own anchor
		float anchorWindow = 16.0f;	//stance: anchor height over the support datum, gross window
		float wheel = 8.0f;		//stance: buried/airborne envelope threshold
		float wheelSpread = 45.0f;	//stance: max clearance spread across one rig's wheels
		float visual = 2.0f;	//apply-verify: chassis error tolerance
		float yaw = 0.02f;		//radians, apply-verify heading error
	};

	//everything the engine side gathers in one frame about a standing vehicle. pure data,
	//no pointers. corners are world-space ground heights at the four probe corners, wheels
	//are flats-excluded local z plus measured world bottom clearance
	struct StanceEvidence
	{
		float chassisWorld9[9] = {};
		Vec3 chassisWorldPos;
		Vec3 actorWorldPos;
		float actorYaw = 0;
		float wheelLocalZ[6] = {};
		float wheelClearance[6] = {};
		bool wheelMeasured[6] = {};
		uint8_t wheelMask = 0;
		Vec3 cornerWorld[4];
		float supportDatum = 0;
		bool supportValid = false;
		bool transientsActive = false;
		bool motionSettled = true;
	};

	//shell provenance: live rigid body or synthesised from the presentation. a null liveShell
	//synthesises with a zero model offset, and the measured offset is recovered afterwards
	inline PoseV3 SynthesisePose(const StanceEvidence& evidence, const RigidPose* liveShell,
		uint32_t geometrySignature)
	{
		PoseV3 pose;
		pose.shell = liveShell ? *liveShell
			: ShellFromPresentation(evidence.chassisWorld9, evidence.chassisWorldPos, Vec3());
		pose.modelOffsetInShell = ShellFromWorld(pose.shell, evidence.chassisWorldPos);
		pose.actorAnchorInShell = ShellFromWorld(pose.shell, evidence.actorWorldPos);
		for (int w = 0; w < 6; w++) pose.wheelLocalZ[w] = evidence.wheelLocalZ[w];
		pose.wheelMask = evidence.wheelMask;
		float shell9[9];
		HavokBody::MatrixFromRotation(pose.shell.rotation, shell9);
		pose.supportMode = shell9[8] < 0.5f ? kSupport_Body : kSupport_Wheels;
		//an unfit or absent plane leaves the zero normal, which only rolled support reads
		if (evidence.supportValid)
			SupportPlaneInShell(pose.shell, evidence.cornerWorld, 4,
				pose.supportNormalInShell, pose.supportPlaneOffsetInShell);
		pose.geometrySignature = geometrySignature;
		return pose;
	}

	enum ValidateReason
	{
		kReason_None, kReason_NotFinite, kReason_Transients, kReason_Motion,
		kReason_Anchor, kReason_Wheels, kReason_AllAirborne, kReason_Support,
		kReason_Rolled
	};

	constexpr float kRolledCapsuleExtent = 10.0f;

	inline Outcome StanceVerdict(Outcome outcome, ValidateReason reason, ValidateReason* out)
	{
		if (out) *out = reason;
		return outcome;
	}

	//the one decision function: the design's invariants composed over one frame of evidence.
	//fail wins over unmeasurable wins over pass
	inline Outcome ValidateStance(const StanceEvidence& evidence, const PoseV3& pose,
		const Tolerances& tolerances, ValidateReason* outReason)
	{
		if (ValidateFinite(pose) != kPass)
			return StanceVerdict(kFail, kReason_NotFinite, outReason);
		//a transient capture is rejected, not deferred, the caller retries after settling
		if (evidence.transientsActive)
			return StanceVerdict(kFail, kReason_Transients, outReason);
		if (!evidence.motionSettled)
			return StanceVerdict(kUnmeasurable, kReason_Motion, outReason);
		if (!HavokBody::Finite(tolerances.anchorWindow) || tolerances.anchorWindow < 0
			|| !HavokBody::Finite(tolerances.wheel) || tolerances.wheel < 0)
			return StanceVerdict(kFail, kReason_Anchor, outReason);
		if (evidence.supportValid) {
			if (!HavokBody::Finite(evidence.supportDatum))
				return StanceVerdict(kUnmeasurable, kReason_Support, outReason);
			float anchorZ = WorldFromShell(pose.shell, pose.actorAnchorInShell).z;
			if (!HavokBody::Finite(anchorZ)
				|| std::fabs(anchorZ - evidence.supportDatum) > tolerances.anchorWindow)
				return StanceVerdict(kFail, kReason_Anchor, outReason);
		}
		else if (pose.supportMode != kSupport_Body)
			return StanceVerdict(kUnmeasurable, kReason_Support, outReason);
		//a vehicle on its side is never forced through the wheel plane
		if (pose.supportMode == kSupport_Body)
			return ValidateSupportMode(pose, kRolledCapsuleExtent) == kPass
				? StanceVerdict(kPass, kReason_None, outReason)
				: StanceVerdict(kFail, kReason_Rolled, outReason);
		if (!pose.wheelMask) return StanceVerdict(kPass, kReason_None, outReason);
		//the failure signatures are shared displacement: buried means every measured wheel
		//sits below the envelope, airborne means every one floats above it. per-wheel
		//absolutes are deliberately not judged, healthy rigs carry fixed bone biases well
		//beyond any shared window (corvega rears -16, flatbed fronts +24)
		bool anyMeasured = false;
		float lowest = 0, highest = 0;
		for (int w = 0; w < 6; w++) {
			if (!(pose.wheelMask & (1 << w)) || !evidence.wheelMeasured[w]) continue;
			float clearance = evidence.wheelClearance[w];
			if (!HavokBody::Finite(clearance))
				return StanceVerdict(kFail, kReason_Wheels, outReason);
			if (!anyMeasured) { lowest = clearance; highest = clearance; }
			else {
				if (clearance < lowest) lowest = clearance;
				if (clearance > highest) highest = clearance;
			}
			anyMeasured = true;
		}
		if (!anyMeasured)
			return StanceVerdict(kUnmeasurable, kReason_Wheels, outReason);
		if (highest < -tolerances.wheel)
			return StanceVerdict(kFail, kReason_Wheels, outReason);
		if (lowest > tolerances.wheel)
			return StanceVerdict(kFail, kReason_AllAirborne, outReason);
		//fixed bone biases are bounded, a runaway spread means some wheel carries an
		//accumulated offset no rig authors (the surviving-scene-graph ratchet)
		if (HavokBody::Finite(tolerances.wheelSpread) && tolerances.wheelSpread > 0
			&& highest - lowest > tolerances.wheelSpread)
			return StanceVerdict(kFail, kReason_Wheels, outReason);
		return StanceVerdict(kPass, kReason_None, outReason);
	}

	//the ApplyReferencePose law: the lean that renders chassisTargetWorld under a root
	//already rotated to rootWorld9
	inline void LeanFromChassisWorld(const float* rootWorld9, const float* chassisTargetWorld9,
		float* leanLocal9)
	{
		float t[9];
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				t[r * 3 + c] = rootWorld9[r] * chassisTargetWorld9[c]
					+ rootWorld9[3 + r] * chassisTargetWorld9[3 + c]
					+ rootWorld9[6 + r] * chassisTargetWorld9[6 + c];
		for (int i = 0; i < 9; i++) leanLocal9[i] = t[i];
	}

	//NiMatrix3::MakeZRotation writes cos/sin/0, -sin/cos/0, 0/0/1, so model column 1 is the
	//heading direction (sin h, cos h) the staged parked root faces
	inline void RootFromYaw(float yaw, float* rootWorld9)
	{
		if (!HavokBody::Finite(yaw)) yaw = 0;
		float s = std::sin(yaw), c = std::cos(yaw);
		rootWorld9[0] = c;  rootWorld9[1] = s; rootWorld9[2] = 0;
		rootWorld9[3] = -s; rootWorld9[4] = c; rootWorld9[5] = 0;
		rootWorld9[6] = 0;  rootWorld9[7] = 0; rootWorld9[8] = 1;
	}

	//what the legacy record stores, so old consumers and old builds keep working
	struct V2Projection
	{
		Vec3 refPosition;
		float refYaw = 0;
		HavokBody::Rotation bodyRotation;
		float leanLocal9[9] = {};
	};

	inline void ProjectV2(const PoseV3& pose, V2Projection& out)
	{
		out.refPosition = WorldFromShell(pose.shell, pose.actorAnchorInShell);
		out.refYaw = HeadingFromShell(pose.shell.rotation);
		out.bodyRotation = pose.shell.rotation;
		float shell9[9], model9[9], root9[9];
		HavokBody::MatrixFromRotation(pose.shell.rotation, shell9);
		ModelFromShellMatrix(shell9, model9);
		RootFromYaw(out.refYaw, root9);
		LeanFromChassisWorld(root9, model9, out.leanLocal9);
	}
}
