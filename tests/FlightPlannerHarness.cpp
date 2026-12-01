#include "../dynamics/FlightPlanner.h"
#include "../dynamics/RotorDynamics.h"
#include "../dynamics/HoverBikePolish.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <limits>
#include <new>

//global new is instrumented, any allocation inside a guarded planner call fails
//the allocation-free gate
static bool g_guard = false;
static int g_guardAllocs = 0;

void* operator new(std::size_t n)
{
	if (g_guard) g_guardAllocs++;
	return std::malloc(n ? n : 1);
}
void* operator new[](std::size_t n)
{
	if (g_guard) g_guardAllocs++;
	return std::malloc(n ? n : 1);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace FlightPlanner;
using FlightShell::kReject_ActorRoot;
using FlightShell::kReject_VehicleRoot;
using FlightShell::kReject_ClutterRoot;
using FlightShell::kReject_SteepNormal;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool NearF(float a, float b, float tol)
{
	return std::fabs(a - b) <= tol;
}

//shell axis bounds from the generated proxy nif, occupant box approximates the
//character controller capsule
constexpr float kHx = 100.0f;
constexpr float kHy = 48.5f;
constexpr float kZlo = 24.0f;
constexpr float kZhi = 133.0f;
constexpr float kEnvR = 111.2f;
constexpr float kOccH = 14.0f;
constexpr float kOccZlo = 0.0f;
constexpr float kOccZhi = 70.0f;

enum BodyClass { kStatic, kActor, kActiveVehicle, kParkedVehicle, kClutter };

struct Box
{
	float mn[3];
	float mx[3];
	int cls;
	unsigned refID;
};

struct World
{
	Box boxes[16];
	int boxCount = 0;
	bool hasGround = true;
	float groundZ = 0;
	bool ramp = false;
	float rampX0 = 0;
	float rampX1 = 0;
	float rampSlope = 0;
	float rampNormalZ = 1.0f;
};

static void AddBox(World& w, float x0, float y0, float z0, float x1, float y1,
	float z1, int cls, unsigned refID)
{
	if (w.boxCount >= 16) return;
	Box& b = w.boxes[w.boxCount++];
	b.mn[0] = x0; b.mn[1] = y0; b.mn[2] = z0;
	b.mx[0] = x1; b.mx[1] = y1; b.mx[2] = z1;
	b.cls = cls;
	b.refID = refID;
}

static float GroundZAt(const World& w, float x)
{
	if (!w.hasGround) return -1.0e9f;
	if (!w.ramp || x <= w.rampX0) return w.groundZ;
	float top = w.groundZ + (w.rampX1 - w.rampX0) * w.rampSlope;
	if (x >= w.rampX1) return top;
	return w.groundZ + (x - w.rampX0) * w.rampSlope;
}

static float GroundNormalZAt(const World& w, float x)
{
	return w.ramp && x > w.rampX0 && x < w.rampX1 ? w.rampNormalZ : 1.0f;
}

static void ShapeBounds(const CastRequest& rq, float& hx, float& hy,
	float& zlo, float& zhi)
{
	if (rq.kind == kCastOccupant) {
		hx = hy = kOccH; zlo = kOccZlo; zhi = kOccZhi;
		return;
	}
	if (rq.shape == kShapeYawEnvelope) {
		hx = hy = kEnvR; zlo = kZlo; zhi = kZhi;
		return;
	}
	//exact live shape, the mock only sweeps it axis aligned so exact-shape
	//tests keep yaw near zero, the corner gate proves envelope selection
	hx = kHx; hy = kHy; zlo = kZlo; zhi = kZhi;
}

static bool BoxesOverlap(const float amn[3], const float amx[3], const Box& b)
{
	for (int i = 0; i < 3; i++)
		if (amx[i] <= b.mn[i] || amn[i] >= b.mx[i]) return false;
	return true;
}

static bool SweepBox(const float amn[3], const float amx[3], const float d[3],
	const Box& b, float& tEnter, int& axis, float& sign)
{
	float t0 = 0, t1 = 1.0f;
	axis = -1;
	for (int i = 0; i < 3; i++) {
		if (std::fabs(d[i]) < 1.0e-6f) {
			if (amx[i] <= b.mn[i] || amn[i] >= b.mx[i]) return false;
			continue;
		}
		float tA = (b.mn[i] - amx[i]) / d[i];
		float tB = (b.mx[i] - amn[i]) / d[i];
		float lo = tA < tB ? tA : tB;
		float hi = tA < tB ? tB : tA;
		if (lo > t0) {
			t0 = lo;
			axis = i;
			sign = d[i] > 0 ? -1.0f : 1.0f;
		}
		if (hi < t1) t1 = hi;
	}
	if (t0 > t1 || t0 >= 1.0f || axis < 0) return false;
	tEnter = t0;
	return true;
}

static CastResult Execute(const World& w, const CastRequest& rq)
{
	CastResult r;
	r.valid = true;
	float hx, hy, zlo, zhi;
	ShapeBounds(rq, hx, hy, zlo, zhi);
	if (rq.kind == kCastSupport) {
		float depth = rq.startPos.z - rq.endPos.z;
		if (depth <= 0) return r;
		float bottom = rq.startPos.z + zlo;
		float bestGap = 1.0e9f;
		float bestNz = 1.0f;
		int bestCls = -1;
		unsigned bestId = 0;
		if (w.hasGround) {
			float gz = GroundZAt(w, rq.startPos.x);
			float gap = bottom - gz;
			if (gap >= 0 && gap <= depth) {
				bestGap = gap;
				bestNz = GroundNormalZAt(w, rq.startPos.x);
				bestCls = kStatic;
				r.hitCount++;
			}
		}
		for (int i = 0; i < w.boxCount; i++) {
			const Box& b = w.boxes[i];
			if (rq.startPos.x + hx <= b.mn[0] || rq.startPos.x - hx >= b.mx[0]
				|| rq.startPos.y + hy <= b.mn[1] || rq.startPos.y - hy >= b.mx[1])
				continue;
			float gap = bottom - b.mx[2];
			if (gap < 0 || gap > depth) continue;
			r.hitCount++;
			if (gap < bestGap) {
				bestGap = gap;
				bestNz = 1.0f;
				bestCls = b.cls;
				bestId = b.refID;
			}
		}
		if (bestCls < 0) return r;
		if (bestCls == kActor || bestCls == kActiveVehicle
			|| bestCls == kParkedVehicle) {
			r.trafficVeto = true;
			r.trafficRefID = bestId;
			r.rejectMask |= bestCls == kActor
				? kReject_ActorRoot : kReject_VehicleRoot;
			return r;
		}
		if (bestCls == kClutter) {
			r.rejectMask |= kReject_ClutterRoot;
			return r;
		}
		if (bestNz < 0.55f) {
			r.rejectMask |= kReject_SteepNormal;
			return r;
		}
		r.hasSupport = true;
		r.supportFraction = bestGap / depth;
		float nx = bestNz < 1.0f ? -std::sqrt(1.0f - bestNz * bestNz) : 0;
		r.supportNormal = { nx, 0, bestNz };
		return r;
	}
	float amn[3] = { rq.startPos.x - hx, rq.startPos.y - hy, rq.startPos.z + zlo };
	float amx[3] = { rq.startPos.x + hx, rq.startPos.y + hy, rq.startPos.z + zhi };
	float d[3] = { rq.endPos.x - rq.startPos.x, rq.endPos.y - rq.startPos.y,
		rq.endPos.z - rq.startPos.z };
	float best = 2.0f;
	Vec3 bestN = { 0, 0, 0 };
	for (int i = 0; i < w.boxCount; i++) {
		const Box& b = w.boxes[i];
		if (BoxesOverlap(amn, amx, b)) {
			r.hitCount++;
			r.startOverlap = true;
			float cx = 0.5f * (amn[0] + amx[0]) - 0.5f * (b.mn[0] + b.mx[0]);
			float cy = 0.5f * (amn[1] + amx[1]) - 0.5f * (b.mn[1] + b.mx[1]);
			float cz = 0.5f * (amn[2] + amx[2]) - 0.5f * (b.mn[2] + b.mx[2]);
			float cl = std::sqrt(cx * cx + cy * cy + cz * cz);
			if (cl > 0.001f) r.startNormal = { cx / cl, cy / cl, cz / cl };
			if (b.cls == kActor || b.cls == kActiveVehicle
				|| b.cls == kParkedVehicle) {
				r.trafficVeto = true;
				r.trafficRefID = b.refID;
			}
			continue;
		}
		float tEnter;
		int axis;
		float sign;
		if (!SweepBox(amn, amx, d, b, tEnter, axis, sign)) continue;
		r.hitCount++;
		if (b.cls == kActor || b.cls == kActiveVehicle
			|| b.cls == kParkedVehicle) {
			r.trafficVeto = true;
			r.trafficRefID = b.refID;
		}
		if (tEnter < best) {
			best = tEnter;
			bestN = { 0, 0, 0 };
			if (axis == 0) bestN.x = sign;
			else if (axis == 1) bestN.y = sign;
			else bestN.z = sign;
		}
	}
	if (w.hasGround) {
		for (int k = 0; k <= 10; k++) {
			float t = k / 10.0f;
			float x = rq.startPos.x + d[0] * t;
			float bottom = rq.startPos.z + zlo + d[2] * t;
			float gz = GroundZAt(w, x);
			if (bottom < gz - 0.01f) {
				r.hitCount++;
				if (t <= 0) r.startOverlap = true;
				else if (t < best) {
					best = t;
					float nz = GroundNormalZAt(w, x);
					float nx = nz < 1.0f ? -std::sqrt(1.0f - nz * nz) : 0;
					bestN = { nx, 0, nz };
				}
				break;
			}
		}
	}
	if (best <= 1.0f) {
		r.hasObstruction = true;
		r.obstructionFraction = best;
		r.obstructionNormal = bestN;
	}
	return r;
}

struct Rig
{
	State st;
	Params p;
	World w;
	Snapshot snap;
	CastResult supportOverride;
	bool useSupportOverride = false;
	CastResult safetyOverride;
	bool useSafetyOverride = false;
	bool useLandingSite = false;
	LandingFootprint::Status siteStatus = LandingFootprint::kSafe;
	float siteGroundAboveHullGround = 0;
};

static float s_crossingSpeed = .5f;

static void InitRig(Rig& rg, float gap = 32.0f, float speed = 10.0f)
{
	rg.p.intermediateSpeedFraction = s_crossingSpeed;
	rg.snap.hasBody = true;
	rg.snap.powered = true;
	rg.snap.proxyRefID = 0xB36;
	rg.snap.tokens = { 1, 1, 1, 1, 1 };
	rg.snap.position = { 0, 0, GroundZAt(rg.w, 0) + gap - kZlo };
	rg.snap.velocity = { speed, 0, 0 };
	rg.snap.requestedVelocity = { speed, 0, 0 };
}

static Command Step(Rig& rg, float dt, std::uint32_t granted = 16,
	bool integrate = true)
{
	g_guard = true;
	std::uint32_t n = BeginFrame(rg.st, rg.p, rg.snap, granted);
	for (std::uint32_t i = 0; i < n; i++) {
		CastResult res = rg.useSupportOverride
			&& rg.st.pending[i].kind == kCastSupport
			? rg.supportOverride : rg.useSafetyOverride && rg.st.pending[i].kind == kCastSafety
			? rg.safetyOverride : Execute(rg.w, rg.st.requests[i]);
		ConsumeResult(rg.st, rg.p, i, res);
	}
	if (rg.useLandingSite && rg.st.admitted) {
		rg.st.landingSite.status = rg.siteStatus;
		rg.st.landingSite.supportedWheels = rg.siteStatus == LandingFootprint::kSafe ? 4 : 0;
		rg.st.landingSite.gap = rg.snap.position.z + kZlo - GroundZAt(rg.w, rg.snap.position.x)
			- rg.siteGroundAboveHullGround;
	}
	Command cmd = FinishFrame(rg.st, rg.p, dt);
	g_guard = false;
	if (!integrate || cmd.mode == kAwaitingBody) return cmd;
	if (cmd.mode == kStartOverlap && cmd.recoveryStep == 1) {
		//integrator consumes the restore step, body made inert and reseated
		rg.snap.position = rg.st.lastSafePos;
		rg.snap.yaw = rg.st.lastSafeYaw;
		rg.snap.pitch = rg.st.lastSafePitch;
		rg.snap.roll = rg.st.lastSafeRoll;
		rg.snap.velocity = { 0, 0, 0 };
		rg.snap.yawRate = 0;
		return cmd;
	}
	float vzNext = cmd.linearVelocity.z - 9.8f * dt;
	rg.snap.position.x += cmd.linearVelocity.x * dt * 70.0f;
	rg.snap.position.y += cmd.linearVelocity.y * dt * 70.0f;
	rg.snap.position.z += vzNext * dt * 70.0f;
	rg.snap.velocity = { cmd.linearVelocity.x, cmd.linearVelocity.y, vzNext };
	rg.snap.yaw += cmd.yawRate * dt;
	rg.snap.yawRate = cmd.yawRate;
	rg.snap.pitch += cmd.pitchRate * dt;
	rg.snap.roll += cmd.rollRate * dt;
	return cmd;
}

static float GapOf(const Rig& rg)
{
	return rg.snap.position.z + kZlo - GroundZAt(rg.w, rg.snap.position.x);
}

static void GateHoverError()
{
	Rig low;
	InitRig(low, 12.0f, 0);
	low.snap.requestedVelocity = { 0, 0, 0 };
	Command c = Step(low, 1.0f / 60.0f, 16, false);
	Check(c.verticalAccel > 9.8f, "hover below desired gap accelerates upward");
	Rig high;
	InitRig(high, 60.0f, 0);
	high.snap.requestedVelocity = { 0, 0, 0 };
	c = Step(high, 1.0f / 60.0f, 16, false);
	Check(c.verticalAccel < 9.8f, "hover above desired gap accelerates downward");
	Rig rising;
	InitRig(rising, 32.0f, 0);
	rising.snap.requestedVelocity = { 0, 0, 0 };
	rising.snap.velocity = { 0, 0, 2.0f };
	c = Step(rising, 1.0f / 60.0f, 16, false);
	Check(c.verticalAccel < 9.8f, "damping opposes upward vertical velocity");
	Rig falling;
	InitRig(falling, 32.0f, 0);
	falling.snap.requestedVelocity = { 0, 0, 0 };
	falling.snap.velocity = { 0, 0, -2.0f };
	c = Step(falling, 1.0f / 60.0f, 16, false);
	Check(c.verticalAccel > 9.8f, "damping opposes downward vertical velocity");
}

static void GateSupportRejection()
{
	Rig rg;
	InitRig(rg, 32.0f, 0);
	rg.snap.requestedVelocity = { 0, 0, 0 };
	rg.useSupportOverride = true;
	rg.supportOverride.valid = true;
	rg.supportOverride.rejectMask = kReject_ActorRoot;
	rg.supportOverride.trafficVeto = true;
	rg.supportOverride.trafficRefID = 77;
	rg.supportOverride.trafficFraction = 0.1f;	//the actor sits just below the shell
	Command c = Step(rg, 1.0f / 60.0f, 16, false);
	Check(!rg.st.supportEverSeen && c.mode == kTrafficBrake
		&& rg.st.trafficRefID == 77,
		"actor below shell is traffic veto never a hover datum");
	Rig steep;
	InitRig(steep, 32.0f, 0);
	steep.snap.requestedVelocity = { 0, 0, 0 };
	steep.useSupportOverride = true;
	steep.supportOverride.valid = true;
	steep.supportOverride.rejectMask = kReject_SteepNormal;
	c = Step(steep, 1.0f / 60.0f, 16, false);
	Check(!steep.st.supportEverSeen && c.mode != kTrafficBrake,
		"steep normal support is rejected without a traffic veto");
	Rig clut;
	InitRig(clut, 32.0f, 0);
	clut.snap.requestedVelocity = { 0, 0, 0 };
	clut.useSupportOverride = true;
	clut.supportOverride.valid = true;
	clut.supportOverride.rejectMask = kReject_ClutterRoot;
	c = Step(clut, 1.0f / 60.0f, 16, false);
	Check(!clut.st.supportEverSeen,
		"movable clutter never becomes the hover datum");
}

static void GateEmptyPath()
{
	Rig rg;
	InitRig(rg);
	bool capped16 = true;
	Command c;
	for (int i = 0; i < 120; i++) {
		c = Step(rg, 1.0f / 60.0f);
		if (c.castsIssued > 16) capped16 = false;
	}
	Check(c.mode == kCruise && c.speedCap > 23.5f
		&& rg.snap.position.x > 1300.0f && capped16 && c.searchDepth == 0,
		"empty path cruises at full cap on the direct candidate");
}

static void GateKerb()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 500, -2000, 0, 700, 2000, 12, kStatic, 1);
	bool badMode = false;
	for (int i = 0; i < 240; i++) {
		Command c = Step(rg, 1.0f / 60.0f);
		if (c.mode == kTrafficBrake || c.mode == kHardBlocked) badMode = true;
	}
	Check(!badMode && rg.snap.position.x > 1500.0f,
		"kerb below hover gap is overflown without a climb plan");
}

static void GateRock()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 600, -2000, 0, 700, 2000, 40, kStatic, 1);
	bool sawClimb = false;
	bool badMode = false;
	float rise = 0;
	for (int i = 0; i < 360; i++) {
		Command c = Step(rg, 1.0f / 60.0f);
		if (c.mode == kClimbing && rg.st.plan.valid) {
			sawClimb = true;
			rise = rg.st.plan.rise;
		}
		if (c.mode == kTrafficBrake) badMode = true;
	}
	Check(sawClimb && NearF(rise, 32.0f, 0.5f) && !badMode
		&& rg.snap.position.x > 1200.0f,
		"rock forces the first rise candidate and is crossed");
}

static void GateThinLedge()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 600, -2000, 0, 20000, 2000, 50, kStatic, 1);
	bool badMode = false;
	for (int i = 0; i < 360; i++) {
		Command c = Step(rg, 1.0f / 60.0f);
		if (c.mode == kTrafficBrake) badMode = true;
	}
	float platGap = rg.snap.position.z + kZlo - 50.0f;
	Check(!badMode && rg.snap.position.x > 1000.0f
		&& platGap > 20.0f && platGap < 60.0f,
		"ledge is climbed and the support datum moves to the platform");
}

static void GateOrdinaryRamp()
{
	Rig rg;
	rg.w.ramp = true;
	rg.w.rampX0 = 500;
	rg.w.rampX1 = 1500;
	rg.w.rampSlope = 0.3f;
	rg.w.rampNormalZ = 0.958f;
	InitRig(rg);
	bool hardStuck = false;
	int hardRun = 0;
	for (int i = 0; i < 480; i++) {
		Command c = Step(rg, 1.0f / 60.0f);
		hardRun = c.mode == kHardBlocked ? hardRun + 1 : 0;
		if (hardRun > 90) hardStuck = true;
	}
	Check(!hardStuck && rg.snap.position.z > 100.0f && rg.st.supportEverSeen
		&& rg.st.supportAge < 0.2f,
		"ordinary ramp is climbed with an eligible support datum");
}

static void GateSteepRamp()
{
	Rig rg;
	rg.w.ramp = true;
	rg.w.rampX0 = 500;
	rg.w.rampX1 = 570;
	rg.w.rampSlope = 1.7f;
	rg.w.rampNormalZ = 0.5f;
	InitRig(rg);
	CastRequest sup;
	sup.kind = kCastSupport;
	sup.startPos = { 535, 0, 40 };
	sup.endPos = { 535, 0, 40 - 320 };
	CastResult sr = Execute(rg.w, sup);
	Check(!sr.hasSupport && (sr.rejectMask & kReject_SteepNormal) != 0,
		"steep face support sample carries the steep reject class");
	bool badMode = false;
	for (int i = 0; i < 480; i++) {
		Command c = Step(rg, 1.0f / 60.0f);
		if (c.mode == kTrafficBrake) badMode = true;
	}
	Check(!badMode && rg.snap.position.x > 800.0f
		&& rg.snap.position.z > 100.0f,
		"steep ramp is treated as an obstacle and climbed by the ladder");
}

static void GateLowWall()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 600, -2000, 0, 640, 2000, 150, kStatic, 1);
	float rise = 0;
	bool sawClimb = false;
	//the three-tier ladder brakes at the face and climbs before crossing, the
	//budget covers that full sequence
	for (int i = 0; i < 720; i++) {
		Command c = Step(rg, 1.0f / 60.0f);
		if (c.mode == kClimbing && rg.st.plan.valid && !sawClimb) {
			sawClimb = true;
			rise = rg.st.plan.rise;
		}
	}
	Check(sawClimb && rise >= 128.0f && rise <= 192.0f
		&& rg.snap.position.x > 900.0f,
		"low bounded wall inside the rise limit is overflown");
}

static void GateTallWall()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 600, -2000, 0, 640, 2000, 600, kStatic, 1);
	Command c;
	float maxX = 0;
	for (int i = 0; i < 300; i++) {
		c = Step(rg, 1.0f / 60.0f);
		if (rg.snap.position.x > maxX) maxX = rg.snap.position.x;
	}
	float speed = Length(rg.snap.velocity);
	Check(c.mode == kHardBlocked && speed < 0.5f && maxX < 560.0f
		&& c.speedCap < 0.5f,
		"wall above maximum rise causes braking not climbing");
}

static void GateUngated()
{
	Rig rg;
	InitRig(rg);
	rg.p.clearanceGated = false;
	AddBox(rg.w, 600, -2000, 0, 640, 2000, 600, kStatic, 1);
	Command c;
	for (int i = 0; i < 60; i++) c = Step(rg, 1.0f / 60.0f);
	Check(c.mode == kCruise && c.speedCap >= rg.p.maxPlanarSpeed - 0.01f,
		"ungated craft keeps pilot authority at a blocking wall");
	Rig veto;
	InitRig(veto, 32.0f, 0);
	veto.p.clearanceGated = false;
	veto.snap.requestedVelocity = { 0, 0, 0 };
	veto.useSupportOverride = true;
	veto.supportOverride.valid = true;
	veto.supportOverride.rejectMask = kReject_ActorRoot;
	veto.supportOverride.trafficVeto = true;
	veto.supportOverride.trafficRefID = 77;
	c = Step(veto, 1.0f / 60.0f, 16, false);
	Check(c.mode == kCruise, "ungated craft ignores the traffic veto");
}

static void GateLowOverhang()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 600, -2000, 100, 700, 2000, 800, kStatic, 1);
	Command c;
	float maxX = 0;
	for (int i = 0; i < 300; i++) {
		c = Step(rg, 1.0f / 60.0f);
		if (rg.snap.position.x > maxX) maxX = rg.snap.position.x;
	}
	Check(c.mode == kHardBlocked && maxX < 560.0f,
		"low overhang blocks every candidate and brakes");
}

static void GateActorVeto()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 600, -60, 0, 660, 60, 130, kActor, 42);
	Command c;
	bool climbed = false;
	for (int i = 0; i < 240; i++) {
		c = Step(rg, 1.0f / 60.0f);
		if (rg.st.nextCandidate != 0 || c.searchDepth != 0) climbed = true;
	}
	Check(c.mode == kTrafficBrake && !climbed && rg.st.trafficRefID == 42
		&& Length(rg.snap.velocity) < 0.5f && rg.snap.position.x < 520.0f,
		"actor cancels the ladder and forces a traffic brake");
}

static void GateVehicleVeto()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 600, -60, 0, 800, 60, 130, kActiveVehicle, 43);
	Command c;
	for (int i = 0; i < 240; i++) c = Step(rg, 1.0f / 60.0f);
	bool active = c.mode == kTrafficBrake && rg.st.trafficRefID == 43
		&& rg.snap.position.x < 520.0f;
	Rig pk;
	InitRig(pk);
	AddBox(pk.w, 600, -60, 0, 800, 60, 130, kParkedVehicle, 44);
	for (int i = 0; i < 240; i++) c = Step(pk, 1.0f / 60.0f);
	bool parked = c.mode == kTrafficBrake && pk.st.trafficRefID == 44
		&& pk.snap.position.x < 520.0f;
	Check(active && parked,
		"active and parked vehicles are never auto-overflown");
}

static void GateInitialOverlap()
{
	Rig rg;
	InitRig(rg, 32.0f, 4.0f);
	AddBox(rg.w, 5000, -300, 0, 5400, 300, 200, kStatic, 9);
	for (int i = 0; i < 60; i++) Step(rg, 1.0f / 60.0f);
	float safeX = rg.st.lastSafePos.x;
	Check(rg.st.lastSafeValid && safeX < 4000.0f,
		"a clear supported pose is banked as last safe");
	rg.snap.position = { 5200, 0, 8 };
	rg.snap.velocity = { 0.2f, 0, 0 };
	Command t = Step(rg, 1.0f / 60.0f);
	Check(t.mode != kStartOverlap,
		"a single overlap report brakes without entering recovery");
	Step(rg, 1.0f / 60.0f);
	Step(rg, 1.0f / 60.0f);	//streak confirms, then the probe verify decides
	Command a = Step(rg, 1.0f / 60.0f);
	Check(a.mode == kStartOverlap && a.recoveryStep == 0
		&& a.linearVelocity.z >= 0,
		"confirmed start overlap enters recovery without a teleport");
	bool refused = false;
	for (int i = 0; i < 6 && !refused; i++) {
		Command r = Step(rg, 1.0f / 60.0f);
		refused = !rg.st.lastSafeValid && r.recoveryStep == 0
			&& !NearF(rg.snap.position.x, safeX, 400.0f);
	}
	Check(refused, "a distant last safe is refused and invalidated, not restored");
	rg.snap.position = { 5060, 0, 8 };
	rg.st.lastSafePos = { 4880, 0, 8 };
	rg.st.lastSafeYaw = rg.snap.yaw;
	rg.st.lastSafePitch = 0;
	rg.st.lastSafeRoll = 0;
	rg.st.lastSafeValid = true;
	bool restored = false;
	for (int i = 0; i < 6 && !restored; i++) {
		Step(rg, 1.0f / 60.0f);
		restored = rg.st.requestCount == 1
			&& rg.st.pending[0].kind == kCastOverlapVerify
			&& NearF(rg.snap.position.x, 4880.0f, 1.0f);
	}
	Check(restored, "recovery spends one verify cast and restores a local last safe");
	bool released = false;
	for (int i = 0; i < 3 && !released; i++)
		released = Step(rg, 1.0f / 60.0f).mode != kStartOverlap;
	Check(released, "a clear verify releases overlap recovery");
}

static void GateCliff()
{
	Rig rg;
	InitRig(rg);
	for (int i = 0; i < 60; i++) Step(rg, 1.0f / 60.0f);
	rg.w.hasGround = false;
	Command c;
	bool heldInGrace = true;
	for (int i = 0; i < 12; i++) {
		c = Step(rg, 1.0f / 60.0f);
		if (c.verticalAccel < 9.0f) heldInGrace = false;
	}
	Check(heldInGrace, "grace period retains the last support datum");
	for (int i = 0; i < 120; i++) c = Step(rg, 1.0f / 60.0f);
	Check(rg.snap.velocity.z > -3.5f && rg.snap.velocity.z < -1.5f
		&& c.verticalAccel < 9.9f,
		"missing support becomes a gentle controlled descent");
}

static void GateReverse()
{
	Rig rg;
	InitRig(rg, 32.0f, -8.0f);
	AddBox(rg.w, -640, -2000, 0, -600, 2000, 600, kStatic, 1);
	bool reversedCast = false;
	Command c;
	for (int i = 0; i < 300; i++) {
		c = Step(rg, 1.0f / 60.0f);
		for (std::uint32_t k = 0; k < rg.st.requestCount; k++)
			if (rg.st.pending[k].kind == kCastRouteSegment
				&& rg.st.requests[k].endPos.x < rg.st.requests[k].startPos.x)
				reversedCast = true;
	}
	Check(reversedCast && c.mode == kHardBlocked
		&& rg.snap.position.x > -560.0f && Length(rg.snap.velocity) < 0.5f,
		"reverse travel plans backwards and brakes at a blocked wall");
}

static void GateYawAround()
{
	Rig rg;
	InitRig(rg);
	AddBox(rg.w, 700, -140, 0, 740, -40, 600, kStatic, 1);
	rg.snap.requestedYawRate = 1.2f;
	Command c = Step(rg, 1.0f / 60.0f, 16, false);
	bool allEnvelope = true;
	for (std::uint32_t k = 0; k < rg.st.requestCount; k++) {
		const PendingCast& pc = rg.st.pending[k];
		if ((pc.kind == kCastRouteSegment || pc.kind == kCastSafety)
			&& rg.st.requests[k].shape != kShapeYawEnvelope)
			allEnvelope = false;
	}
	Check(c.mode == kCruise && rg.st.plan.valid && rg.st.plan.rise == 0
		&& allEnvelope,
		"yawing around an obstruction proves a curved direct route");
	Rig straight;
	InitRig(straight);
	AddBox(straight.w, 700, -140, 0, 740, -40, 600, kStatic, 1);
	Step(straight, 1.0f / 60.0f, 16, false);
	Check(!straight.st.plan.valid && straight.st.nextCandidate == 1,
		"the same obstruction blocks the straight direct route");
}

static void GateShapeSelection()
{
	Rig rg;
	InitRig(rg);
	Step(rg, 1.0f / 60.0f, 16, false);
	bool allExact = rg.st.requestCount > 1;
	for (std::uint32_t k = 0; k < rg.st.requestCount; k++)
		if (rg.st.requests[k].shape != kShapeExactLive) allExact = false;
	Check(allExact,
		"fixed orientation segments select the exact live shape");
	Rig corner;
	InitRig(corner);
	AddBox(corner.w, 340, -96, 0, 356, -80, 600, kStatic, 1);
	corner.snap.requestedYawRate = 0.8f;
	Step(corner, 1.0f / 60.0f, 16, false);
	bool envelopeUsed = false;
	bool exactWouldMiss = true;
	for (std::uint32_t k = 0; k < corner.st.requestCount; k++) {
		if (corner.st.pending[k].kind != kCastRouteSegment) continue;
		if (corner.st.requests[k].shape == kShapeYawEnvelope) envelopeUsed = true;
		CastRequest exact = corner.st.requests[k];
		exact.shape = kShapeExactLive;
		CastResult res = Execute(corner.w, exact);
		if (res.hasObstruction || res.startOverlap) exactWouldMiss = false;
	}
	Check(envelopeUsed && exactWouldMiss && !corner.st.plan.valid,
		"a thin corner between yaw endpoints is caught only by the envelope");
}

static void GateReachability()
{
	//from distance the diagonal climb is provable at full speed, so the hold only
	//binds when the wall is too close for the climb to finish en route
	Rig far;
	InitRig(far, 32.0f, 6.0f);
	far.snap.requestedVelocity = { 24.0f, 0, 0 };
	AddBox(far.w, 600, -2000, 0, 640, 2000, 250, kStatic, 1);
	for (int i = 0; i < 40 && !(far.st.plan.valid && far.st.plan.rise > 0); i++)
		Step(far, 1.0f / 60.0f, 16, false);
	Check(far.st.plan.valid && far.st.plan.rise >= 224.0f
		&& far.st.plan.speedCap > 20.0f,
		"a distant wall is climbed en route at full speed");
	Rig rg;
	InitRig(rg, 32.0f, 0.5f);
	rg.snap.position = { 380, 0, 8 };
	rg.snap.requestedVelocity = { 24.0f, 0, 0 };
	AddBox(rg.w, 600, -2000, 0, 640, 2000, 250, kStatic, 1);
	for (int i = 0; i < 80 && !(rg.st.plan.valid && rg.st.plan.rise > 0); i++)
		Step(rg, 1.0f / 60.0f, 16, false);
	Check(rg.st.plan.valid && rg.st.plan.rise >= 224.0f
		&& rg.st.plan.speedCap < 6.0f,
		"planar speed is capped until the rise is physically reachable");
}

static float RunConvergence(float hz)
{
	Rig rg;
	InitRig(rg, 80.0f, 0);
	rg.snap.requestedVelocity = { 0, 0, 0 };
	int frames = (int)(5.0f * hz);
	for (int i = 0; i < frames; i++) Step(rg, 1.0f / hz);
	return GapOf(rg);
}

static void GateConvergence()
{
	float g30 = RunConvergence(30.0f);
	float g60 = RunConvergence(60.0f);
	float g75 = RunConvergence(75.0f);
	float g120 = RunConvergence(120.0f);
	float lo = g30, hi = g30;
	float all[4] = { g30, g60, g75, g120 };
	for (int i = 1; i < 4; i++) {
		if (all[i] < lo) lo = all[i];
		if (all[i] > hi) hi = all[i];
	}
	Check(NearF(g60, 32.0f, 2.0f) && hi - lo < 1.0f,
		"hover converges to the same gap at 30 60 75 and 120 Hz");
}

static void GateNaN()
{
	Rig rg;
	InitRig(rg);
	rg.snap.position.x = std::numeric_limits<float>::quiet_NaN();
	Command c = Step(rg, 1.0f / 60.0f, 16, false);
	Check(c.mode == kHardBlocked && c.faults > 0
		&& c.linearVelocity.x == 0 && c.speedCap == 0,
		"non-finite snapshot fails safe with zero commands");
	Rig rg2;
	InitRig(rg2);
	std::uint32_t n = BeginFrame(rg2.st, rg2.p, rg2.snap, 16);
	for (std::uint32_t i = 0; i < n; i++)
		ConsumeResult(rg2.st, rg2.p, i, Execute(rg2.w, rg2.st.requests[i]));
	c = FinishFrame(rg2.st, rg2.p, std::numeric_limits<float>::quiet_NaN());
	Check(c.mode == kHardBlocked && c.faults > 0,
		"non-finite dt fails safe");
	Rig rg3;
	InitRig(rg3);
	n = BeginFrame(rg3.st, rg3.p, rg3.snap, 16);
	for (std::uint32_t i = 0; i < n; i++) {
		CastResult res = Execute(rg3.w, rg3.st.requests[i]);
		if (rg3.st.pending[i].kind == kCastRouteSegment)
			res.obstructionFraction = std::numeric_limits<float>::quiet_NaN();
		ConsumeResult(rg3.st, rg3.p, i, res);
	}
	c = FinishFrame(rg3.st, rg3.p, 1.0f / 60.0f);
	Check(!rg3.st.plan.valid && c.faults > 0,
		"a non-finite cast result never approves a candidate");
}

static bool TokenChangeInvalidates(Rig& rg)
{
	std::uint32_t n = BeginFrame(rg.st, rg.p, rg.snap, 16);
	bool invalidated = !rg.st.plan.valid && !rg.st.lastSafeValid;
	bool route = false;
	for (std::uint32_t i = 0; i < n; i++) {
		if (rg.st.pending[i].kind == kCastRouteSegment) route = true;
		ConsumeResult(rg.st, rg.p, i, Execute(rg.w, rg.st.requests[i]));
	}
	FinishFrame(rg.st, rg.p, 1.0f / 60.0f);
	return invalidated && route;
}

static void GateTokenInvalidation()
{
	Rig rg;
	InitRig(rg);
	for (int i = 0; i < 30; i++) Step(rg, 1.0f / 60.0f);
	Check(rg.st.plan.valid && rg.st.lastSafeValid,
		"cruise establishes a plan and a last safe pose");
	rg.snap.tokens.world = 2;
	bool world = TokenChangeInvalidates(rg);
	rg.snap.tokens.bodyGeneration = 2;
	bool body = TokenChangeInvalidates(rg);
	rg.snap.tokens.direction = 2;
	bool direction = TokenChangeInvalidates(rg);
	Check(world && body && direction,
		"body world and direction token changes invalidate cached plans");
}

static void GateTwoSessions()
{
	Rig a;
	Rig b;
	Rig cx;
	InitRig(a);
	InitRig(b);
	InitRig(cx);
	FlightScheduler sch;
	bool capped = true;
	Command ca, cb, cc;
	for (int f = 0; f < 30; f++) {
		SessionNeed needs[3];
		needs[0] = { 1, false, false, 0 };
		needs[1] = { 2, false, false, 0 };
		needs[2] = { 3, false, false, 0 };
		Needs na = QueryNeeds(a.st, a.p, a.snap);
		Needs nb = QueryNeeds(b.st, b.p, b.snap);
		Needs nc = QueryNeeds(cx.st, cx.p, cx.snap);
		needs[0].overlapVerify = na.overlapVerify;
		needs[0].supportDue = na.supportDue;
		needs[0].candidateReserve = na.candidateReserve;
		needs[1].overlapVerify = nb.overlapVerify;
		needs[1].supportDue = nb.supportDue;
		needs[1].candidateReserve = nb.candidateReserve;
		needs[2].overlapVerify = nc.overlapVerify;
		needs[2].supportDue = nc.supportDue;
		needs[2].candidateReserve = nc.candidateReserve;
		SessionGrant grants[3];
		g_guard = true;
		SchedulerBeginFrame(sch);
		SchedulerPlan(sch, needs, 3, grants);
		g_guard = false;
		ca = Step(a, 1.0f / 60.0f, grants[0].tokens);
		cb = Step(b, 1.0f / 60.0f, grants[1].tokens);
		cc = Step(cx, 1.0f / 60.0f, grants[2].tokens);
		if (ca.castsIssued + cb.castsIssued + cc.castsIssued > 16) capped = false;
		if (sch.lastFrameGranted > 16) capped = false;
	}
	Check(ca.mode == kCruise && cb.mode == kCruise && a.st.plan.valid
		&& b.st.plan.valid && capped,
		"two independent sessions both hold complete plans");
	Check(cc.mode == kCruise && cx.st.plan.valid,
		"a third session shares the pool since the nine-session rework");
	SessionNeed wide[kMaxSessions + 1];
	SessionGrant wideGrants[kMaxSessions + 1];
	for (std::uint32_t i = 0; i <= kMaxSessions; i++) {
		wide[i] = { i + 100, false, true, 0 };
		wideGrants[i] = SessionGrant();
	}
	FlightScheduler sch2;
	SchedulerBeginFrame(sch2);
	SchedulerPlan(sch2, wide, kMaxSessions + 1, wideGrants);
	Check(wideGrants[kMaxSessions].tokens == 0
		&& !wideGrants[kMaxSessions].admitted,
		"a session beyond the pool limit gets no grant");
}

static void GateBudgetExpiry()
{
	Rig rg;
	InitRig(rg);
	for (int i = 0; i < 30; i++) Step(rg, 1.0f / 60.0f);
	float capBefore = rg.st.speedCap;
	bool monotone = true;
	float last = capBefore;
	Command c;
	for (int i = 0; i < 300; i++) {
		c = Step(rg, 1.0f / 60.0f, 2);
		if (c.speedCap > last + 0.001f) monotone = false;
		last = c.speedCap;
	}
	Check(capBefore == rg.p.maxPlanarSpeed && monotone && c.speedCap < 1.0f
		&& Length(rg.snap.velocity) < 1.5f && rg.st.deferrals > 0,
		"query budget expiry decays the speed cap toward zero");
}

static void GateHardCap()
{
	Rig a;
	Rig b;
	InitRig(a);
	InitRig(b);
	AddBox(a.w, 600, -2000, 0, 640, 2000, 900, kStatic, 1);
	AddBox(b.w, 600, -2000, 0, 640, 2000, 900, kStatic, 1);
	a.snap.occupantCount = 2;
	a.snap.occupantOffset[0] = { 0, 0, 70 };
	a.snap.occupantOffset[1] = { -20, 0, 70 };
	FlightScheduler sch;
	bool capped = true;
	bool atomicA = true;
	bool atomicB = true;
	bool aGotRoute = false;
	bool bGotRoute = false;
	for (int f = 0; f < 80; f++) {
		Needs na = QueryNeeds(a.st, a.p, a.snap);
		Needs nb = QueryNeeds(b.st, b.p, b.snap);
		SessionNeed needs[2];
		needs[0] = { 1, na.overlapVerify, na.supportDue, na.candidateReserve };
		needs[1] = { 2, nb.overlapVerify, nb.supportDue, nb.candidateReserve };
		SessionGrant grants[2];
		SchedulerBeginFrame(sch);
		SchedulerPlan(sch, needs, 2, grants);
		Command ca = Step(a, 1.0f / 60.0f, grants[0].tokens);
		Command cb = Step(b, 1.0f / 60.0f, grants[1].tokens);
		std::uint32_t total = ca.castsIssued + cb.castsIssued;
		SchedulerNoteIssued(sch, total);
		if (total > 16) capped = false;
		std::uint32_t routeA = 0;
		for (std::uint32_t k = 0; k < a.st.requestCount; k++)
			if (a.st.pending[k].routeWork) routeA++;
		std::uint32_t routeB = 0;
		for (std::uint32_t k = 0; k < b.st.requestCount; k++)
			if (b.st.pending[k].routeWork) routeB++;
		if (routeA != 0 && routeA != 12) atomicA = false;
		if (routeB != 0 && routeB != 4) atomicB = false;
		if (routeA == 12) aGotRoute = true;
		if (routeB == 4) bGotRoute = true;
	}
	Check(capped && sch.peakFrame <= 16,
		"a fully blocked two session search never exceeds 16 casts a frame");
	Check(atomicA && atomicB && aGotRoute && bGotRoute
		&& sch.totalDeferrals > 0,
		"candidate reservations are spent whole or deferred whole");
}

static void GateManyContacts()
{
	Rig rg;
	InitRig(rg, 32.0f, 0);
	rg.snap.requestedVelocity = { 0, 0, 0 };
	for (int i = 0; i < 12; i++)
		AddBox(rg.w, -50.0f + i * 8.0f, -20, 0, -46.0f + i * 8.0f, 20,
			2.0f + i * 2.0f, kStatic, 100 + i);
	std::uint32_t maxHits = 0;
	for (int f = 0; f < 10; f++) {
		std::uint32_t n = BeginFrame(rg.st, rg.p, rg.snap, 16);
		g_guard = true;
		for (std::uint32_t i = 0; i < n; i++) {
			CastResult res = Execute(rg.w, rg.st.requests[i]);
			if (res.hitCount > maxHits) maxHits = res.hitCount;
			ConsumeResult(rg.st, rg.p, i, res);
		}
		FinishFrame(rg.st, rg.p, 1.0f / 60.0f);
		g_guard = false;
	}
	Check(maxHits > 8, "a cast reporting more than eight contacts is consumed");
}

static void GateRoundTrip()
{
	Check(NearF(GameToMetres(MetresToGame(3.7f)), 3.7f, 1.0e-4f)
		&& NearF(MetresToGame(GameToMetres(259.0f)), 259.0f, 1.0e-3f),
		"metre and game unit conversions round trip");
	Check(NearF(HavokToGame(GameToHavok(123.4f)), 123.4f, 1.0e-3f)
		&& NearF(GameToHavok(MetresToGame(1.0f)), 10.0012494f, 1.0e-5f),
		"havok position conversions round trip through game units");
	//engine initialisers 0xf3d3b0/0xf3d3d0, also used by pick endpoints at 0x4a3e90.
	const float nativeScale=static_cast<float>(69.99125671386719/10.0);
	const float nativeInverse=1.0f/nativeScale;
	Check(kGameUnitsPerHavokPos==nativeScale, "havok position scale matches engine initialisation");
	const float positions[]={-85000.0f,-54000.0f,5200.0f,85000.0f};
	for (float world:positions)
		Check(NearF(HavokToGame(world*nativeInverse),world,.01f)
			&& NearF(GameToHavok(world),world*nativeInverse,.002f),
			"world coordinates agree with engine pick conversion without location dependent drift");
}

static void RotXYZ(float p, float r, float yw, int order, float x, float y, float z,
	float& ox, float& oy, float& oz)
{
	float x1, y1, z1;
	if (order == 0) {
		//Rx then Ry
		y1 = std::cos(p) * y - std::sin(p) * z;
		z1 = std::sin(p) * y + std::cos(p) * z;
		x1 = x;
		float x2 = std::cos(r) * x1 + std::sin(r) * z1;
		float z2 = -std::sin(r) * x1 + std::cos(r) * z1;
		x1 = x2; z1 = z2;
	} else {
		//Ry then Rx
		float x2 = std::cos(r) * x + std::sin(r) * z;
		float z2 = -std::sin(r) * x + std::cos(r) * z;
		y1 = std::cos(p) * y - std::sin(p) * z2;
		z1 = std::sin(p) * y + std::cos(p) * z2;
		x1 = x2;
	}
	ox = std::cos(yw) * x1 - std::sin(yw) * y1;
	oy = std::sin(yw) * x1 + std::cos(yw) * y1;
	oz = z1;
}

static void GateYawEnvelope()
{
	//the hoverbike shell aabb from the generated nif, used only as a realistic test
	//volume, the runtime derives its own from the live shape
	Vec3 mn = { -100.098f, -48.450f, 24.0f };
	Vec3 mx = { 100.0f, 48.469f, 133.162f };
	float maxPitch = 0.6f, maxRoll = 0.5f;
	YawEnvelope env = ComputeYawEnvelope(mn, mx, maxPitch, maxRoll);
	Check(env.valid, "yaw envelope derives from a realistic shell aabb");
	bool contained = true;
	float worst = 0;
	for (int pi = -4; pi <= 4 && contained; pi++)
	for (int ri = -4; ri <= 4 && contained; ri++)
	for (int yi = 0; yi < 24 && contained; yi++)
	for (int order = 0; order < 2 && contained; order++)
	for (int c = 0; c < 8; c++) {
		float p = maxPitch * pi / 4.0f;
		float r = maxRoll * ri / 4.0f;
		float yw = 6.2831853f * yi / 24.0f;
		float x = (c & 1) ? mx.x : mn.x;
		float y = (c & 2) ? mx.y : mn.y;
		float z = (c & 4) ? mx.z : mn.z;
		float ox, oy, oz;
		RotXYZ(p, r, yw, order, x, y, z, ox, oy, oz);
		float rad = std::sqrt(ox * ox + oy * oy);
		if (rad > env.halfXY + 0.01f || oz > env.maxZ + 0.01f || oz < env.minZ - 0.01f) {
			contained = false;
			worst = rad;
		}
	}
	Check(contained, "every corner under every sampled attitude and yaw stays inside the envelope");
	(void)worst;
	YawEnvelope flat = ComputeYawEnvelope(mn, mx, 0, 0);
	float corner = std::sqrt(mn.x * mn.x + mx.y * mx.y);
	Check(flat.valid && NearF(flat.halfXY, corner, 0.5f)
		&& NearF(flat.minZ, mn.z, 0.01f) && NearF(flat.maxZ, mx.z, 0.01f),
		"zero tilt envelope is the flat corner radius and the box heights");
	YawEnvelope tighter = ComputeYawEnvelope(mn, mx, 0.2f, 0.2f);
	Check(tighter.valid && tighter.halfXY < env.halfXY && tighter.maxZ < env.maxZ + 0.01f,
		"envelope tightens monotonically with the attitude bounds");
	Vec3 bad = { std::nanf(""), 0, 0 };
	Check(!ComputeYawEnvelope(bad, mx, 0.5f, 0.5f).valid
		&& !ComputeYawEnvelope(mx, mn, 0.5f, 0.5f).valid,
		"nan and inverted aabb inputs yield no envelope");
}

static void GateLandingObstruction()
{
	Rig rg;
	InitRig(rg, 54.0f, 0);
	rg.p.absoluteHold = true;
	rg.p.clearanceGated = false;
	rg.p.minimumHullGap = 32;
	rg.p.desiredHullGap = 20000;
	rg.snap.velocity.z = -0.13f;
	rg.snap.verticalCommand = -9;
	rg.useSafetyOverride = true;
	rg.safetyOverride.valid = true;
	rg.safetyOverride.hasObstruction = true;
	rg.safetyOverride.obstructionFraction = 0.2f;
	rg.safetyOverride.obstructionNormal = { 0, 0, 1 };
	rg.safetyOverride.trafficVeto = true;
	rg.safetyOverride.trafficRefID = 0xFF00220D;
	Command c = Step(rg, 1.0f / 75.0f, 16, false);
	Check(rg.st.safetyBlocked && c.linearVelocity.z < -0.1f && c.mode == kCruise,
		"avoidance off preserves descent past a nearby hopper safety hit for havok to resolve");
	rg.p.clearanceGated = true;
	c = Step(rg, 1.0f / 75.0f, 16, false);
	Check(rg.st.safetyBlocked && c.linearVelocity.z >= 0,
		"avoidance on still projects descent away from the obstruction");
}

static void InitLandingRig(Rig& rg, float gap = 125.0f, float scale = 1.0f)
{
	InitRig(rg, gap, 0);
	rg.p.absoluteHold = true;
	rg.p.clearanceGated = false;
	rg.p.minimumHullGap = rg.p.landingHullGap = 32.0f * scale;
	rg.p.desiredHullGap = 20000;
	rg.p.supportCastDepth = 1200;
	rg.snap.verticalCommand = -9;
}

static void GateFinalSettle()
{
	const float steps[] = { 1.0f / 30, 1.0f / 60, 1.0f / 75, 1.0f / 120 };
	for (float dt : steps) {
		Rig rg;
		InitLandingRig(rg);
		Step(rg, dt);
		Check(rg.st.landing == kLandingSettle, "slow final descent captures with gear locked down");
		rg.snap.verticalCommand = 0;
		float lowest = GapOf(rg);
		float restAt = -1;
		for (int i = 0; i < int(3.0f / dt); i++) {
			Step(rg, dt);
			if (GapOf(rg) < lowest) lowest = GapOf(rg);
			if (restAt < 0 && rg.st.landing == kLandingRest) restAt = (i + 1) * dt;
		}
		std::printf("final settle %.0f fps: rest %.2fs minimum %.2f final %.2f\n",
			1.0f / dt, restAt, lowest, GapOf(rg));
		Check(restAt > 0 && restAt < 2.0f && rg.st.landing == kLandingRest
			&& lowest > 29.130f && NearF(GapOf(rg), 32, 0.5f),
			"released descend completes the last segment within two seconds without clipping wheels");
		rg.snap.verticalCommand = 0.01f;
		Step(rg, dt);
		Check(rg.st.landing == kLandingNone, "even the first spooling climb command cancels settling");
	}
	Rig hover;
	InitLandingRig(hover, 80);
	hover.snap.verticalCommand = 0;
	for (int i = 0; i < 120; i++) Step(hover, 1.0f / 60);
	Check(hover.st.landing == kLandingNone && NearF(GapOf(hover), 80, 0.5f),
		"a deliberate low hover does not become an automatic landing");
	Rig travel;
	InitLandingRig(travel, 134);
	travel.p.minimumHullGap = 135;
	travel.p.landingHullGap = 0;
	Step(travel, 1.0f / 60);
	travel.snap.verticalCommand = 0;
	for (int i = 0; i < 120; i++) Step(travel, 1.0f / 60);
	Check(travel.st.landing == kLandingNone && GapOf(travel) > 134,
		"moving gear retains its travel clearance and never starts final settling");
	Rig fast;
	InitLandingRig(fast, 90);
	fast.snap.velocity.x = fast.snap.requestedVelocity.x = 10;
	Step(fast, 1.0f / 60);
	Check(fast.st.landing == kLandingNone, "a low pass does not capture final settling");
	Rig high;
	InitLandingRig(high, 300);
	Step(high, 1.0f / 60);
	Check(high.st.landing == kLandingNone, "the earlier approach retains pilot vertical control");
	Rig active;
	InitLandingRig(active, 90);
	Step(active, 1.0f / 60);
	active.snap.verticalCommand = 0;
	Rig moving = active;
	moving.snap.requestedVelocity.x = 4;
	Step(moving, 1.0f / 60);
	Check(moving.st.landing == kLandingNone, "flying away releases the settle");
	Rig off = active;
	off.snap.powered = false;
	Command c = Step(off, 1.0f / 60);
	Check(off.st.landing == kLandingNone && c.verticalAccel == 0,
		"engine shutdown releases settling without fabricated lift");
	Rig lost = active;
	lost.w.hasGround = false;
	for (int i = 0; i < 20; i++) Step(lost, 1.0f / 60);
	Check(lost.st.landing == kLandingNone && lost.st.supportAge > lost.p.supportGrace,
		"expired support releases settling over missing terrain");
	Rig reloaded = active;
	reloaded.snap.tokens.bodyGeneration++;
	Step(reloaded, 1.0f / 60);
	Check(reloaded.st.landing == kLandingNone,
		"a recreated body cannot inherit another body's landing capture");
	Rig noGrant = active;
	Step(noGrant, 1.0f / 60, 0);
	Check(noGrant.st.landing == kLandingNone && noGrant.st.mode == kAwaitingBody,
		"loss of flight authority clears final settling");
	Rig noGear = active;
	noGear.p.minimumHullGap = noGear.p.landingHullGap = 0;
	Step(noGear, 1.0f / 60);
	Check(noGear.st.landing == kLandingNone, "losing the gear binding releases final settling");
	Rig invalid = active;
	invalid.snap.position.z = std::numeric_limits<float>::quiet_NaN();
	Step(invalid, 1.0f / 60, 16, false);
	Check(invalid.st.landing == kLandingNone && !invalid.st.holdValid,
		"an invalid body sample clears both landing capture and its old altitude hold");
	Rig badDt = active;
	Step(badDt, std::numeric_limits<float>::quiet_NaN(), 16, false);
	Check(badDt.st.landing == kLandingNone && !badDt.st.holdValid,
		"an invalid timestep cannot preserve landing control");
	Rig edge = active;
	edge.w.groundZ -= 1000;
	edge.st.supportTimer = 0;
	Step(edge, 1.0f / 60);
	Check(edge.st.landing == kLandingNone,
		"moving off a roof does not continue settling toward far lower ground");
	Check(active.st.landing == kLandingSettle,
		"other sessions and their resets leave this bird's settle alone");
	const float scales[] = { 0.5f, 2.0f };
	for (float scale : scales) {
		Rig rg;
		InitLandingRig(rg, 125.0f * scale, scale);
		Step(rg, 1.0f / 60);
		rg.snap.verticalCommand = 0;
		for (int i = 0; i < 180; i++) Step(rg, 1.0f / 60);
		Check(rg.st.landing == kLandingRest && NearF(GapOf(rg), 32 * scale, 0.5f),
			"final capture and resting clearance follow the loaded bird's scale");
	}
	Rig approach;
	InitLandingRig(approach, 2800);
	approach.p.supportCastDepth = 4000;
	approach.p.minimumHullGap = 135;
	approach.p.landingHullGap = 0;
	approach.snap.velocity.z = approach.snap.verticalCommand = -18;
	for (int i = 0; i < 225; i++) Step(approach, 1.0f / 75);
	Check(GapOf(approach) > 109.041f && approach.st.landing == kLandingNone,
		"fast approach clears the full three-second gear deployment");
	approach.p.minimumHullGap = approach.p.landingHullGap = 32;
	for (int i = 0; i < 225; i++) {
		Step(approach, 1.0f / 75);
		if (approach.st.landing != kLandingNone) approach.snap.verticalCommand = 0;
	}
	Check(approach.st.landing == kLandingRest && NearF(GapOf(approach), 32, 0.5f),
		"gear lock hands the approach into a completed settle after descend is released");
}

static Command RotorStep(Rig& rg, RotorDynamics::State& rotor, bool climb, float dt)
{
	RotorDynamics::Input input;
	input.motor = rg.snap.powered;
	input.climb = climb;
	input.airborne = GapOf(rg) > 92;
	input.settled = GapOf(rg) <= 35 && std::fabs(rg.snap.velocity.z) < 0.3f;
	RotorDynamics::Update(rotor, input, dt);
	rg.snap.rotorSpeed = rotor.speed;
	rg.snap.rotorFlight = rotor.flight;
	return Step(rg, dt);
}

static void GateRotorLift()
{
	const int rates[] = { 30, 60, 75, 120 };
	for (int fps : rates) {
		Rig rg;
		InitLandingRig(rg, 32);
		rg.p.rotorcraft = true;
		rg.snap.verticalCommand = 7;
		RotorDynamics::State rotor;
		float dt = 1.0f / fps;
		for (int i = 0; i < int(3.7f * fps); i++) RotorStep(rg, rotor, true, dt);
		Check(NearF(GapOf(rg), 32, 0.5f) && !rotor.flight,
			"held climb stays on the gear until rotor readiness across frame rates");
		for (int i = 0; i < fps * 2; i++) RotorStep(rg, rotor, true, dt);
		Check(rotor.flight && GapOf(rg) > 200,
			"ready rotors release the gear support and lift off on the held command");
	}
	Rig idle;
	InitLandingRig(idle, 32);
	idle.p.rotorcraft = true;
	idle.snap.verticalCommand = 0;
	RotorDynamics::State shaft;
	for (int i = 0; i < 300; i++) RotorStep(idle, shaft, false, 1.0f / 60);
	Check(!shaft.flight && NearF(GapOf(idle), 32, 0.5f),
		"ignition without climb stays grounded after rotor startup completes");
	idle.snap.powered = false;
	for (int i = 0; i < 420; i++) RotorStep(idle, shaft, false, 1.0f / 60);
	Check(shaft.speed == 0 && NearF(GapOf(idle), 32, 0.5f),
		"stopped rotors leave the hull supported by the deployed gear");
	Rig cancelled;
	InitLandingRig(cancelled, 32);
	cancelled.p.rotorcraft = true;
	cancelled.snap.verticalCommand = 7;
	RotorDynamics::State cancelShaft;
	for (int i = 0; i < 210; i++) RotorStep(cancelled, cancelShaft, true, 1.0f / 60);
	for (int i = 0; i < 240; i++) RotorStep(cancelled, cancelShaft, false, 1.0f / 60);
	Check(!cancelShaft.flight && NearF(GapOf(cancelled), 32, 0.5f),
		"released climb cannot take off later from a decaying vertical command");
	Rig flight;
	InitLandingRig(flight, 10000);
	flight.p.rotorcraft = true;
	flight.p.supportCastDepth = 20000;
	flight.snap.verticalCommand = 0;
	RotorDynamics::State full;
	full.speed = 1; full.flight = true;
	for (int i = 0; i < 120; i++) RotorStep(flight, full, false, 1.0f / 60);
	Check(NearF(GapOf(flight), 10000, 0.5f),
		"a loaded airborne bird holds altitude with restored flight rotor speed");
	flight.snap.powered = false;
	Command c = RotorStep(flight, full, false, 1.0f / 60);
	Check(c.verticalAccel > 9.5f && c.verticalAccel < 9.8f,
		"airborne engine cut initially retains almost all rotor lift");
	for (int i = 1; i < 360; i++) c = RotorStep(flight, full, false, 1.0f / 60);
	Check(full.speed < 0.001f && c.verticalAccel < 0.001f
		&& flight.snap.velocity.z < -30 && GapOf(flight) < 5000,
		"winding down exhausts lift and produces a fall instead of permanent hover");
	Rig unsupported;
	InitLandingRig(unsupported, 32);
	unsupported.p.rotorcraft = true;
	unsupported.w.hasGround = false;
	unsupported.snap.powered = false;
	unsupported.snap.rotorSpeed = 0;
	unsupported.snap.rotorFlight = false;
	c = Step(unsupported, 1.0f / 60);
	Check(c.verticalAccel == 0 && unsupported.snap.velocity.z < 0,
		"unknown support cannot become parked gear support in empty space");
	unsupported.snap.rotorSpeed = std::numeric_limits<float>::quiet_NaN();
	c = Step(unsupported, 1.0f / 60, 16, false);
	Check(c.mode == kHardBlocked && !unsupported.st.admitted,
		"invalid rotor speed cannot reach the engine velocity command");
}

static void GateGearClearance()
{
	const float floors[] = { 32.0f, 135.0f };
	for (float floor : floors) {
		Rig rg;
		InitRig(rg, 600.0f, 0);
		rg.p.absoluteHold = true;
		rg.p.clearanceGated = false;
		rg.p.desiredHullGap = 20000;
		rg.p.minimumHullGap = floor;
		rg.p.supportCastDepth = 1200;
		rg.snap.verticalCommand = -12;
		rg.snap.velocity.z = -8;
		float lowest = 600;
		for (int i = 0; i < 600; i++) {
			Step(rg, 1.0f / 60.0f);
			if (GapOf(rg) < lowest) lowest = GapOf(rg);
		}
		std::printf("gear floor %.1f minimum %.2f settled %.2f\n", floor, lowest, GapOf(rg));
		Check(lowest > (floor == 32 ? 29.130f : 109.041f) && NearF(GapOf(rg), floor, 0.5f),
			floor == 32 ? "held descent settles above the deployed wheels"
				: "held descent clears the entire moving gear sweep");
		rg.snap.verticalCommand = 7;
		for (int i = 0; i < 60; i++) Step(rg, 1.0f / 60.0f);
		Check(GapOf(rg) > floor + 100,
			"the gear floor yields immediately to a go-around");
	}
	const float steps[] = { 1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 120.0f };
	for (float dt : steps) {
		Rig rg;
		InitRig(rg, 2800.0f, 0);
		rg.p.absoluteHold = true;
		rg.p.clearanceGated = false;
		rg.p.desiredHullGap = 20000;
		rg.p.minimumHullGap = 135;
		rg.p.supportCastDepth = 4000;
		rg.snap.verticalCommand = rg.snap.velocity.z = -18;
		float lowest = 2800;
		for (int i = 0; i < int(12.0f / dt); i++) {
			Step(rg, dt);
			if (GapOf(rg) < lowest) lowest = GapOf(rg);
		}
		Check(lowest > 109.041f && NearF(GapOf(rg), 135, 0.5f),
			"maximum commanded sink clears the folding path across frame rates");
	}
	Rig gear, plain;
	InitRig(gear, 32, 0);
	gear.p.absoluteHold = true;
	gear.p.clearanceGated = false;
	gear.snap.verticalCommand = -8;
	plain = gear;
	gear.p.minimumHullGap = 135;
	gear.snap.powered = plain.snap.powered = false;
	Command a = Step(gear, 1.0f / 60.0f, 16, false);
	Command b = Step(plain, 1.0f / 60.0f, 16, false);
	Check(a.verticalAccel == 0 && a.verticalAccel == b.verticalAccel,
		"gear cannot supply lift with the engine off");
	gear.snap.powered = plain.snap.powered = true;
	gear.w.hasGround = plain.w.hasGround = false;
	gear.st = State(); plain.st = State();
	a = Step(gear, 1.0f / 60.0f, 16, false);
	b = Step(plain, 1.0f / 60.0f, 16, false);
	Check(a.verticalAccel == b.verticalAccel,
		"unknown support cannot activate the gear floor");
	gear.w.hasGround = plain.w.hasGround = true;
	gear.st = State(); plain.st = State();
	a = Step(gear, 1.0f / 60.0f, 16, false);
	b = Step(plain, 1.0f / 60.0f, 16, false);
	Check(a.verticalAccel > b.verticalAccel && b.verticalAccel < 9.8f,
		"a separate craft with no gear retains its original descent");
}

static void GateLandingFootprint()
{
	const float steps[] = { 1.0f / 30, 1.0f / 60, 1.0f / 120 };
	for (float dt : steps) {
		Rig bird;
		InitLandingRig(bird);
		bird.p.landingFootprintRequired = bird.useLandingSite = true;
		Step(bird, dt);
		Check(bird.st.landing == kLandingSettle, "a safe four-wheel footprint captures the existing final descent");
		bird.snap.verticalCommand = 0;
		for (int i = 0; i < int(2.0f / dt); i++) Step(bird, dt);
		Check(bird.st.landing == kLandingRest && NearF(GapOf(bird), 32, 0.5f),
			"full footprint retains the confirmed final-settle cadence at each frame rate");
	}
	const LandingFootprint::Status bad[] = { LandingFootprint::kUnknown, LandingFootprint::kEdge,
		LandingFootprint::kSlope, LandingFootprint::kUneven, LandingFootprint::kObstructed };
	for (LandingFootprint::Status status : bad) {
		Rig bird;
		InitLandingRig(bird, 32);
		bird.p.landingFootprintRequired = bird.useLandingSite = true;
		bird.siteStatus = status;
		Command cmd = Step(bird, 1.0f / 60, 16, false);
		Check(bird.st.landing == kLandingNone && cmd.verticalAccel < 9.8f,
			"unsafe footprint neither certifies landing nor fights pilot descent with a gear hover floor");
		bird.p.rotorcraft = true;
		bird.snap.rotorFlight = false; bird.snap.rotorSpeed = 0;
		cmd = Step(bird, 1.0f / 60, 16, false);
		Check(cmd.verticalAccel == 0, "unsafe footprint cannot fabricate support under stopped rotors");
	}
	Rig higherWheel;
	InitLandingRig(higherWheel, 125);
	higherWheel.p.landingFootprintRequired = higherWheel.useLandingSite = true;
	higherWheel.siteGroundAboveHullGround = 15;
	Step(higherWheel, 1.0f / 60);
	higherWheel.snap.verticalCommand = 0;
	for (int i = 0; i < 180; i++) Step(higherWheel, 1.0f / 60);
	Check(higherWheel.st.landing == kLandingRest && NearF(GapOf(higherWheel), 47, 0.5f),
		"landing stops at the highest required wheel datum rather than the central hull return");
	higherWheel.siteStatus = LandingFootprint::kEdge;
	Step(higherWheel, 1.0f / 60);
	Check(higherWheel.st.landing == kLandingNone, "a newly exposed wheel releases an already captured landing");
	Rig cached;
	InitLandingRig(cached);
	cached.p.landingFootprintRequired = cached.useLandingSite = true;
	Step(cached, 1.0f / 60, 16, false);
	cached.useLandingSite = false;
	cached.snap.tokens.world++;
	Step(cached, 1.0f / 60, 16, false);
	Check(cached.st.landingSite.status == LandingFootprint::kUnknown && cached.st.landing == kLandingNone,
		"a world or body identity change cannot preserve the prior safe footprint");
	FlightScheduler scheduler;
	SessionNeed need[kMaxSessions];
	SessionGrant grants[kMaxSessions];
	for (unsigned i = 0; i < kMaxSessions; i++) {
		need[i].key = i + 1; need[i].supportDue = true; need[i].candidateReserve = 4;
	}
	SchedulerPlan(scheduler, need, kMaxSessions, grants, LandingFootprint::kWheelCount);
	unsigned total = LandingFootprint::kWheelCount, admitted = 0;
	for (const SessionGrant& grant : grants) { total += grant.tokens; admitted += grant.admitted ? 1 : 0; }
	Check(total <= kFrameCastCeiling && admitted == kMaxSessions,
		"one complete footprint fits inside the existing global cast ceiling with all nine safety grants intact");
	bool supported[kMaxSessions] = {};
	for (unsigned frame = 0; frame < 3; frame++) {
		SchedulerPlan(scheduler, need, kMaxSessions, grants, LandingFootprint::kWheelCount);
		for (unsigned i = 0; i < kMaxSessions; i++) if (grants[i].tokens > 1) supported[i] = true;
	}
	bool fair = true;
	for (bool seen : supported) fair &= seen;
	Check(fair, "footprint reservations cannot starve any of nine birds of its hull support refresh");
}

static void GateRotorDamage()
{
	Rig bird;
	InitLandingRig(bird, 2000);
	bird.p.rotorcraft = true;
	bird.snap.rotorSpeed = 1;
	bird.snap.rotorFlight = true;
	bird.snap.verticalCommand = 8;
	Command healthy = Step(bird, 1.0f / 60, 16, false);
	bird.snap.liftEfficiency = 0.25f;
	bird.snap.yawDisturbance = 0.08f;
	Command damaged = Step(bird, 1.0f / 60, 16, false);
	Check(damaged.verticalAccel < healthy.verticalAccel && damaged.verticalAccel < 9.8f,
		"critical rotor damage limits real thrust below hover even with climb held");
	Check(NearF(damaged.yawRate, 0.08f, 0.001f),
		"rotor damage adds a bounded yaw pull to the physical command");
	bird.snap.requestedYawRate = -0.08f;
	Command countered = Step(bird, 1.0f / 60, 16, false);
	Check(NearF(countered.yawRate, 0, 0.001f), "pilot yaw can counter the damage pull");
	bird.snap.powered = false;
	bird.snap.rotorSpeed = 0.8f;
	Command coast = Step(bird, 1.0f / 60, 16, false);
	Check(NearF(coast.verticalAccel, 9.8f * 0.64f * 0.25f, 0.001f),
		"engine-off rotor inertia retains only the damaged rotor's available lift");
	bird.snap.powered = true;
	bird.snap.rotorSpeed = bird.snap.liftEfficiency = 1;
	bird.snap.yawDisturbance = bird.snap.requestedYawRate = 0;
	Command repaired = Step(bird, 1.0f / 60, 16, false);
	Check(NearF(repaired.verticalAccel, healthy.verticalAccel, 0.001f) && repaired.yawRate == 0,
		"repair restores original thrust and removes yaw disturbance");
	bird.w.hasGround = false;
	bird.st.supportTimer = 0;
	Step(bird, 1.0f / 60, 16, false);
	Check(!bird.st.supportContactValid, "a missed support query cannot confirm a touchdown");
	bird.snap.liftEfficiency = std::numeric_limits<float>::quiet_NaN();
	Command invalid = Step(bird, 1.0f / 60, 16, false);
	Check(invalid.mode == kHardBlocked, "invalid lift cannot enter a physical command");
}

static void GateHoverBoost()
{
	Rig boosted;
	InitRig(boosted, 32, 0);
	float ratio = HoverBikePolish::BoostRatio(.19f, .23f, true);
	boosted.p.maxPlanarSpeed *= ratio;
	boosted.p.planarAccel = HoverBikePolish::Acceleration(7.5f, ratio);
	boosted.p.brakeAccel = 15;
	boosted.snap.requestedVelocity = {43.7f * ratio, 0, 0};
	for (int i = 0; i < 240; ++i) Step(boosted, 1.f / 60);
	Check(boosted.snap.velocity.x > kMaxPlanarSpeed
		&& boosted.snap.velocity.x <= boosted.p.maxPlanarSpeed + .01f,
		"boost traverses cast-approved space above the ordinary speed cap");
	AddBox(boosted.w, boosted.snap.position.x + 1400, -2000, 0,
		boosted.snap.position.x + 1500, 2000, 600, kStatic, 1);
	float face = boosted.snap.position.x + 1400;
	float maxX = boosted.snap.position.x;
	Command command;
	for (int i = 0; i < 300; ++i) {
		command = Step(boosted, 1.f / 60);
		if (boosted.snap.position.x > maxX) maxX = boosted.snap.position.x;
	}
	Check(command.mode == kHardBlocked && Length(boosted.snap.velocity) < .5f
		&& maxX + kHx < face,
		"boost retains braking and full shell clearance at a tall obstruction");
}

int main()
{
	GateHoverBoost();
	GateLandingFootprint();
	GateRotorDamage();
	GateRotorLift();
	GateLandingObstruction();
	GateFinalSettle();
	GateGearClearance();
	GateHoverError();
	GateSupportRejection();
	GateEmptyPath();
	GateKerb();
	GateRock();
	GateThinLedge();
	GateOrdinaryRamp();
	GateSteepRamp();
	GateLowWall();
	GateTallWall();
	GateUngated();
	GateLowOverhang();
	GateActorVeto();
	GateVehicleVeto();
	GateInitialOverlap();
	GateCliff();
	GateReverse();
	GateYawAround();
	GateShapeSelection();
	GateReachability();
	GateConvergence();
	GateNaN();
	GateTokenInvalidation();
	GateTwoSessions();
	GateBudgetExpiry();
	GateHardCap();
	GateManyContacts();
	GateRoundTrip();
	GateYawEnvelope();
	float caps[2] = {};
	for (int variant = 0; variant < 2; ++variant) {
		Rig rg;
		InitRig(rg, 32, 18);
		rg.p.intermediateSpeedFraction = variant ? .75f : .5f;
		rg.snap.requestedVelocity = {24, 0, 0};
		AddBox(rg.w, 800, -2000, 0, 840, 2000, 150, kStatic, 1);
		for (int i = 0; i < 80 && !rg.st.plan.valid; ++i) Step(rg, 1.f / 60, 16, false);
		caps[variant] = rg.st.plan.valid ? rg.st.plan.speedCap : 0;
	}
	Check(NearF(caps[0], 12, .01f) && NearF(caps[1], 18, .01f),
		"same low obstacle earns 75 percent speed after full shell clearance checks");
	s_crossingSpeed = .75f;
	GateLowWall();
	GateThinLedge();
	GateOrdinaryRamp();
	GateSteepRamp();
	GateTallWall();
	GateLowOverhang();
	GateActorVeto();
	GateVehicleVeto();
	GateShapeSelection();
	GateBudgetExpiry();
	s_crossingSpeed = 1.0f;
	GateLowWall();
	GateTallWall();
	GateLowOverhang();
	GateActorVeto();
	GateVehicleVeto();
	Check(g_guardAllocs == 0, "the flight loop makes zero heap allocations");
	std::printf("flight planner %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}
