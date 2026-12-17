"""Verify SteadyChasePolicy, ChaseOrbit steady mode (vehicles + horses + floor), MountSeat saddle smoothing and defaults."""
from pathlib import Path
from tempfile import TemporaryDirectory
import configparser
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
flat = lambda text: re.sub(r"\s+", "", text)

ini = configparser.ConfigParser(interpolation=None)
ini.read(ROOT / "config/NewVegasDrivables.ini")
assert ini["Camera"]["iCameraMotion"] == "1", "iCameraMotion must default to 1 (Reduced)"

menu = flat((ROOT / "drivables/ConfigMenu.cpp").read_text())
assert 'constchar*constkMotionChoices[]={"FULL","REDUCED","STEADY"};' in menu

config_h = flat((ROOT / "drivables/Config.h").read_text())
assert "UInt32cameraMotion=1;" in config_h

mount_seat_src = "\n".join(
    line for line in (ROOT / "drivables/MountSeat.cpp").read_text().splitlines()
    if not line.startswith("#include")
)

policy_test = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include "camera/SteadyChasePolicy.h"
#include "camera/CameraMotionPolicy.h"

using namespace SteadyChasePolicy;

static Vec RunSmooth(int rate, float seconds)
{
	PivotState s;
	Vec out;
	int frames = (int)(seconds * rate + 0.5f);
	float dt = 1.0f / rate;
	for (int i = 0; i <= frames; i++) {
		float t = i * dt;
		float z = 80.0f * t + 10.0f * std::sin(6.2831853f * 1.8f * t);
		float x = 500.0f * t + 6.0f * std::sin(6.2831853f * 2.5f * t);
		out = StepPivot(s, 7, (uint32_t)(i + 1), {x, 0, z}, dt, false);
	}
	return out;
}

int main()
{
	//1. Constant speed has zero planar lag; partial slope feed-forward keeps climb lag well inside reach without crest blowup
	{
		PivotState s100, s250, sAir;
		const float dt = 1.0f / 60.0f;
		Vec out100, out250, outAir;
		for (int i = 0; i < 300; i++) {
			float t = i * dt;
			out100 = StepPivot(s100, 1, (uint32_t)(i + 1), {600.0f * t, -300.0f * t, 100.0f + 100.0f * t}, dt, false);
			out250 = StepPivot(s250, 12, (uint32_t)(i + 1), {0, 0, 250.0f * t}, dt, false);
			outAir = StepPivot(sAir, 11, (uint32_t)(i + 1), {0, 0, 400.0f * t}, dt, true);
		}
		float tEnd = 299 * dt;
		assert(std::fabs(out100.x - 600.0f * tEnd) < 0.5f);
		assert(std::fabs(out100.y - (-300.0f * tEnd)) < 0.5f);
		float lag100 = (100.0f + 100.0f * tEnd) - out100.z;
		float lag250 = (250.0f * tEnd) - out250.z;
		float lagAir = (400.0f * tEnd) - outAir.z;
		assert(lag100 > 0 && lag100 < 26.0f);
		assert(lag250 > 0 && lag250 < 65.0f);
		assert(lagAir > 0 && lagAir < 50.0f);
		//crest overshoot after a 250 u/s climb and 60u step overshoot stay small
		PivotState sCrest, sStep;
		float maxCrest = 0, maxStep = 0;
		for (int i = 0; i < 360; i++) {
			float t = i * dt;
			float crestTgt = t < 2.0f ? 250.0f * t : 500.0f;
			Vec c = StepPivot(sCrest, 13, (uint32_t)(i + 1), {0, 0, crestTgt}, dt, false);
			if (c.z > maxCrest) maxCrest = c.z;
			float stepTgt = i == 0 ? 0.0f : 60.0f;
			Vec st = StepPivot(sStep, 14, (uint32_t)(i + 1), {0, 0, stepTgt}, dt, false);
			if (st.z > maxStep) maxStep = st.z;
		}
		float crestOver = maxCrest - 500.0f;
		float stepOver = maxStep - 60.0f;
		assert(crestOver < 8.5f);
		assert(stepOver < 3.0f);
		std::printf("steady climb lag 100=%.1fu 250=%.1fu 400air=%.1fu | crestOver=%.2fu stepOver=%.2fu\n",
			lag100, lag250, lagAir, crestOver, stepOver);
	}

	//2. Frequency response across 0.25-2 Hz (ground and air) stays near or below unity gain and rejects bumps flat & climbing
	{
		const float dt = 1.0f / 60.0f;
		auto sineGain = [&](float hz, bool airborne) {
			PivotState s;
			float minZ = 1e9f, maxZ = -1e9f;
			int total = (int)(12.0f / dt);
			int measureFrom = (int)(6.0f / dt);
			for (int i = 0; i < total; i++) {
				float t = i * dt;
				Vec o = StepPivot(s, airborne ? 31u : 30u, (uint32_t)(i + 1), {0, 0, 12.0f * std::sin(6.2831853f * hz * t)}, dt, airborne);
				if (i >= measureFrom) {
					if (o.z < minZ) minZ = o.z;
					if (o.z > maxZ) maxZ = o.z;
				}
			}
			return (maxZ - minZ) / 24.0f;
		};
		float g025 = sineGain(0.25f, false), g050 = sineGain(0.50f, false), g100 = sineGain(1.0f, false), g200 = sineGain(2.0f, false);
		float a025 = sineGain(0.25f, true), a050 = sineGain(0.50f, true), a100 = sineGain(1.0f, true);
		assert(g025 <= 1.03f && g050 <= 0.95f && g100 <= 0.60f && g200 <= 0.25f);
		assert(a025 <= 1.03f && a050 <= 1.03f && a100 <= 1.03f);
		PivotState sFlat, sClimb;
		float minFlat = 1e9f, maxFlat = -1e9f;
		float minClimb = 1e9f, maxClimb = -1e9f;
		for (int i = 0; i < 360; i++) {
			float t = i * dt;
			float bump = 12.0f * std::sin(6.2831853f * 2.0f * t);
			Vec flatOut = StepPivot(sFlat, 2, (uint32_t)(i + 1), {300.0f * t, 0, 100.0f + bump}, dt, false);
			Vec climbOut = StepPivot(sClimb, 22, (uint32_t)(i + 1), {300.0f * t, 0, 250.0f * t + bump}, dt, false);
			if (i >= 210) {
				if (flatOut.z < minFlat) minFlat = flatOut.z;
				if (flatOut.z > maxFlat) maxFlat = flatOut.z;
				float climbErr = climbOut.z - 250.0f * t;
				if (climbErr < minClimb) minClimb = climbErr;
				if (climbErr > maxClimb) maxClimb = climbErr;
			}
		}
		float ptpFlat = maxFlat - minFlat;
		float ptpClimb = maxClimb - minClimb;
		assert(ptpFlat < 5.5f);
		assert(ptpClimb < 5.5f);
		std::printf("steady gain ground %.0f%%/%.0f%%/%.0f%%/%.0f%% (0.25/0.5/1/2Hz) air %.0f%%/%.0f%%/%.0f%% | 2Hz +/-12u -> %.2fu flat, %.2fu climbing\n",
			g025 * 100, g050 * 100, g100 * 100, g200 * 100, a025 * 100, a050 * 100, a100 * 100, ptpFlat, ptpClimb);
	}

	//3. Same-frame idempotency, teleport snap, owner switch, NaN safety
	{
		PivotState s;
		Vec a = StepPivot(s, 3, 10, {0, 0, 100}, 1.0f / 60.0f, false);
		Vec b = StepPivot(s, 3, 11, {0, 0, 120}, 1.0f / 60.0f, false);
		Vec repeat = StepPivot(s, 3, 11, {0, 0, 999}, 1.0f / 60.0f, false);
		assert(repeat.z == b.z && repeat.x == b.x);
		Vec nanOut = StepPivot(s, 3, 12, {NAN, 0, 120}, 1.0f / 60.0f, false);
		assert(nanOut.z == b.z);
		Vec tele = StepPivot(s, 3, 13, {1000, 0, 500}, 1.0f / 60.0f, false);
		assert(tele.x == 1000 && tele.z == 500);
		Vec other = StepPivot(s, 4, 14, {5, 6, 7}, 1.0f / 60.0f, false);
		assert(other.x == 5 && other.y == 6 && other.z == 7);
		Vec gap = StepPivot(s, 4, 20, {50, 60, 70}, 1.0f / 60.0f, false);
		assert(gap.x == 50 && gap.y == 60 && gap.z == 70);
		(void)a;
	}

	//4. Framerate invariance across 30, 60, 144 Hz
	{
		Vec a = RunSmooth(30, 2.0f), b = RunSmooth(60, 2.0f), c = RunSmooth(144, 2.0f);
		assert(std::fabs(a.z - c.z) < 0.5f && std::fabs(b.z - c.z) < 0.3f);
		assert(std::fabs(a.x - c.x) < 0.5f && std::fabs(b.x - c.x) < 0.3f);
	}

	//5. Ground floor smoother rises fast without clipping and drops gently (softer in steady)
	{
		FloorState fNormal, fSteady;
		const float dt = 1.0f / 60.0f;
		//start clear above ground
		float l0 = StepFloor(fNormal, 9, 1, 100, 40, true, 30, dt, false);
		float s0 = StepFloor(fSteady, 9, 1, 100, 40, true, 30, dt, true);
		assert(l0 == 0 && s0 == 0);
		//rock spikes up to 110 under camera at 100 -> must clear ground + kFloorMinClearance immediately
		float l1 = StepFloor(fNormal, 9, 2, 100, 110, true, 30, dt, false);
		float s1 = StepFloor(fSteady, 9, 2, 100, 110, true, 30, dt, true);
		assert(100 + l1 >= 110 + kFloorMinClearance - 1e-3f);
		assert(100 + s1 >= 110 + kFloorMinClearance - 1e-3f);
		//same-frame repeat returns cached lift
		assert(StepFloor(fSteady, 9, 2, 100, 0, false, 30, dt, true) == s1);
		//rock passes -> steady eases down more slowly than normal
		for (int i = 0; i < 15; i++) {
			l1 = StepFloor(fNormal, 9, (uint32_t)(3 + i), 100, 40, true, 30, dt, false);
			s1 = StepFloor(fSteady, 9, (uint32_t)(3 + i), 100, 40, true, 30, dt, true);
		}
		assert(s1 > l1 && l1 > 0);
	}

	std::puts("PASS steady chase policy: zero ramp lag, 2Hz bump damping, floor smoothing, framerate invariance, resets");
	return 0;
}
'''

saddle_test = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "camera/CameraMotionPolicy.h"
#include "drivables/Config.h"
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct TESForm { unsigned refID = 1; };
class TESObjectCELL : public TESForm {
public:
	unsigned cellFlags = 0;
	struct Coords { int x = 0, y = 0; }* exteriorCoords = nullptr;
	TESForm* worldSpace = nullptr;
	bool IsInterior() { return (cellFlags & 1) != 0; }
};
class TESObjectREFR : public TESForm {
public:
	NiVector3 position, rotation;
	TESObjectCELL* parentCell = nullptr;
	void* GetRefNiNode() { return this; }
};
class Actor : public TESObjectREFR {
public:
	NiVector3 startingPos;
	float startingZRot = 0;
	TESForm* startingWorldOrCell = nullptr;
};
class PlayerCharacter : public Actor {};
#include "drivables/MountSeat.h"
static float g_saddle = 100.0f;
namespace HorseMount { float SaddleHeight() { return g_saddle; } }
namespace Drivables {
	namespace MountProxyPair { void Bind(Actor*, Actor*) {} }
	void Log(const char*, ...) {}
	void TeleportActor(Actor* a, const NiVector3& p) { a->position = p; }
	void MoveToRef(TESObjectREFR*, TESObjectREFR*, float, float, float) {}
}
''' + mount_seat_src + r'''
int main()
{
	using namespace Drivables;
	Actor mount;
	PlayerCharacter rider;
	TESObjectCELL cell;
	mount.parentCell = rider.parentCell = &cell;
	Config cfg;
	cfg.mountLowSeat = true;
	cfg.seatZOffset = 260;
	cfg.cameraMotion = CameraMotionPolicy::kSteady;
	MountSeat::State st;
	//frame 1 snaps to initial saddle height
	g_saddle = 100.0f;
	float h0 = MountSeat::Place(st, &mount, &rider, cfg, 0, false, 1.0f / 60.0f);
	assert(std::fabs(h0 - 70.0f) < 1e-4f);
	//2 Hz +/-10u stride bob is attenuated over 90%
	float minH = 1e9f, maxH = -1e9f;
	for (int i = 1; i < 240; i++) {
		g_saddle = 100.0f + 10.0f * std::sin(6.2831853f * 2.0f * (i / 60.0f));
		float h = MountSeat::Place(st, &mount, &rider, cfg, 0, false, 1.0f / 60.0f);
		if (i >= 120) {
			if (h < minH) minH = h;
			if (h > maxH) maxH = h;
		}
	}
	assert(maxH - minH < 2.5f);
	std::printf("PASS mount seat saddle smoothing: +/-10u 2Hz stride -> %.2fu peak-to-peak\n", maxH - minH);
	//full and reduced motion sit on the saddle itself, a rear lifts the rider in the same frame
	for (unsigned mode : { (unsigned)CameraMotionPolicy::kFull, (unsigned)CameraMotionPolicy::kReduced }) {
		cfg.cameraMotion = mode;
		MountSeat::State raw;
		g_saddle = 100.0f;
		assert(std::fabs(MountSeat::Place(raw, &mount, &rider, cfg, 0, false, 1.0f / 60.0f) - 70.0f) < 1e-4f);
		g_saddle = 135.0f;
		assert(std::fabs(MountSeat::Place(raw, &mount, &rider, cfg, 0, false, 1.0f / 60.0f) - 105.0f) < 1e-4f);
		g_saddle = 100.0f;
		assert(std::fabs(MountSeat::Place(raw, &mount, &rider, cfg, 0, false, 1.0f / 60.0f) - 70.0f) < 1e-4f);
	}
	//a mode change mid ride starts the steady height from the saddle, not from a stale value
	cfg.cameraMotion = CameraMotionPolicy::kSteady;
	g_saddle = 100.0f;
	MountSeat::Place(st, &mount, &rider, cfg, 0, false, 1.0f / 60.0f);
	cfg.cameraMotion = CameraMotionPolicy::kFull;
	g_saddle = 130.0f;
	MountSeat::Place(st, &mount, &rider, cfg, 0, false, 1.0f / 60.0f);
	cfg.cameraMotion = CameraMotionPolicy::kSteady;
	assert(std::fabs(MountSeat::Place(st, &mount, &rider, cfg, 0, false, 1.0f / 60.0f) - 100.0f) < 1e-4f);
	std::puts("PASS mount seat follows the saddle directly outside steady chase");
	return 0;
}
'''

# Test production ChaseOrbit.cpp directly (Reshape + AimPoint + HullFrame) for cars, tanks and horses
orbit_src = (ROOT / "camera/ChaseOrbit.cpp").read_text()
orbit_src = "\n".join(line for line in orbit_src.splitlines() if not line.startswith("#include"))
orbit_test = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include "camera/ChaseAim.h"
#include "camera/CameraMotionPolicy.h"
#include "camera/SteadyChasePolicy.h"
#include "dynamics/SteadyFrameCore.h"
#include "drivables/Config.h"
#define __thiscall
struct NiVector3 {
	float x = 0, y = 0, z = 0;
	NiVector3() = default;
	NiVector3(float a, float b, float c) : x(a), y(b), z(c) {}
};
struct NiMatrix33 {
	float cr[3][3] = { {1,0,0}, {0,1,0}, {0,0,1} };
};
struct NiTransform { NiMatrix33 rotate; NiVector3 translate; };
struct NiAVObject { NiTransform m_transformWorld; };
struct TESForm {
	UInt32 typeID = 0x3A, refID = 0;
	bool GetIsReference() const { return true; }
};
struct TESObjectREFR : TESForm { NiVector3 position, rotation; };
struct Actor : TESObjectREFR {};
struct BaseProcess {
	bool GetWantsWeaponOut() const { return false; }
	void* GetWeaponInfo() const { return nullptr; }
};
struct PlayerCharacter : Actor {
	BaseProcess* baseProcess = nullptr;
	static PlayerCharacter* GetSingleton();
} g_player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &g_player; }
constexpr UInt32 kFormType_TESObjectREFR = 0x3A;
static void GetFilter(Actor*, UInt32* out) { *out = 0; }
static const uintptr_t kAddr_GetActorFilterInfo = (uintptr_t)&GetFilter;
namespace Drivables {
	static UInt32 g_frame = 1;
	static TESObjectREFR g_car, g_horse;
	static NiAVObject g_carRoot;
	static NiVector3 g_eye;
	static float g_groundZ = 0;
	static bool g_groundHit = false;
	UInt32 DrivablesFrame() { return g_frame; }
	TESForm* LookupForm(UInt32 id) { return id == 10 ? &g_car : id == 20 ? &g_horse : nullptr; }
	void* GetVehicleNode(TESObjectREFR* r) { return r == &g_car ? &g_carRoot : nullptr; }
	void Log(const char*, ...) {}
	namespace FlightQuery {
		bool ReadShapeAabb(TESObjectREFR*, FlightShell::Vec3& low, FlightShell::Vec3& high)
		{
			low = { -100, -50, 0 }; high = { 100, 50, 80 }; return true;
		}
	}
	namespace RiderFirstPerson {
		bool BodyEyePosition(PlayerCharacter*, NiVector3& out) { out = g_eye; return true; }
	}
	namespace SteadyFrame {
		static bool g_anchorLift = false;
		bool Camera(UInt32, const NiVector3&, const NiMatrix33&, NiVector3&, NiMatrix33&) { return false; }
		bool AnchorLift(float& lift) { if (!g_anchorLift) return false; lift = 7.0f; return true; }
	}
	struct GroundContactTrace;
	bool ProbeGround(float, float, float, UInt32, float* outZ, int*, TESForm**, TESObjectREFR*, TESObjectREFR*,
		UInt32*, UInt8**, NiVector3*, GroundContactTrace*)
	{
		if (outZ) *outZ = g_groundZ;
		return g_groundHit;
	}
}
static UInt32 GetTickCount() { return Drivables::g_frame * 16; }
#include "camera/ChaseOrbit.h"
''' + orbit_src + r'''
int main()
{
	using namespace Drivables;
	g_car.refID = 10;
	g_horse.refID = 20;

	//vehicle travel and camera steps alternate out of phase on a flat road
	{
		Config car;
		car.cameraMotion = CameraMotionPolicy::kSteady;
		car.camFrameGap = 200;
		float boom = 0;
		assert(ChaseOrbit::FramedBoom(car, &g_car, 200, 0, 1, boom));
		NiVector3 hull(0, 0, 100);
		for (int i = 0; i < 120; i++) {
			++g_frame;
			float dt = i % 2 ? 0.033f : 0.017f;
			float travel = 0.05f - dt;
			hull.x += 1400 * travel;
			hull.y -= 700 * travel;
			g_carRoot.m_transformWorld.translate = hull;
			ChaseOrbit::Arm(car, 10, 10, false, 0, false, dt);
			NiVector3 anchor(hull.x, hull.y, hull.z + 80);
			NiVector3 desired(hull.x, hull.y - 400, anchor.z), look(hull.x, hull.y + 100, anchor.z), centre, aim;
			bool framed = false;
			assert(ChaseOrbit::Reshape(desired, anchor, look, centre, framed) && framed);
			assert(ChaseOrbit::AimPoint(aim));
			assert(std::fabs(centre.x - hull.x) < 0.01f && std::fabs(centre.y - hull.y) < 0.01f);
			assert(std::fabs(aim.x - hull.x) < 0.01f && std::fabs(aim.y - hull.y) < 0.01f);
			assert(std::fabs(desired.x - hull.x) < 0.01f && std::fabs(desired.y - (hull.y - 400)) < 0.01f);
		}
		ChaseOrbit::Disarm();
	}

	//1. Unsteadied pitching/rolling tank in STEADY mode: level pivot, damped Z, lockstep aim
	{
		Config tank;
		tank.cameraMotion = CameraMotionPolicy::kSteady;
		tank.tracked = 1;
		tank.camFrameGap = 200;
		tank.camFramePivotAbove = 30;
		tank.camFrameAimHeight = 0.5f;
		float boom = 0;
		assert(ChaseOrbit::FramedBoom(tank, &g_car, 200, 0, 1, boom));
		float minPivotZ = 1e9f, maxPivotZ = -1e9f, maxSwingX = 0;
		for (int i = 0; i < 300; i++) {
			g_frame = (UInt32)(i + 1);
			float t = i / 60.0f;
			float z = 100.0f + 12.0f * std::sin(6.2831853f * 2.0f * t);
			float tilt = 0.2f * std::sin(6.2831853f * 2.0f * t);
			float c = std::cos(tilt), s = std::sin(tilt);
			g_carRoot.m_transformWorld.translate = { 0, 0, z };
			g_carRoot.m_transformWorld.rotate.cr[0][0] = c; g_carRoot.m_transformWorld.rotate.cr[0][1] = 0; g_carRoot.m_transformWorld.rotate.cr[0][2] = s;
			g_carRoot.m_transformWorld.rotate.cr[1][0] = 0; g_carRoot.m_transformWorld.rotate.cr[1][1] = 1; g_carRoot.m_transformWorld.rotate.cr[1][2] = 0;
			g_carRoot.m_transformWorld.rotate.cr[2][0] = -s; g_carRoot.m_transformWorld.rotate.cr[2][1] = 0; g_carRoot.m_transformWorld.rotate.cr[2][2] = c;
			ChaseOrbit::Arm(tank, 10, 10, false, 0, false, 1.0f / 60.0f);
			NiVector3 anchor(0, 0, z + 80), desired(0, -300, z + 80), look(0, 100, z + 80), centre;
			bool framed = false;
			assert(ChaseOrbit::Reshape(desired, anchor, look, centre, framed) && framed);
			if (i >= 180) {
				if (centre.z < minPivotZ) minPivotZ = centre.z;
				if (centre.z > maxPivotZ) maxPivotZ = centre.z;
				if (std::fabs(centre.x) > maxSwingX) maxSwingX = std::fabs(centre.x);
			}
		}
		assert(maxSwingX < 0.01f);
		assert(maxPivotZ - minPivotZ < 6.5f);
		ChaseOrbit::Disarm();
	}

	//2. Horse in STEADY mode: smoothed centre (framed=true so 0x94a0c0 orbits it) + dt-based head bob filter
	{
		Config horse;
		horse.cameraMotion = CameraMotionPolicy::kSteady;
		horse.livingMount = 1;
		horse.camFrameAimHeight = 0.5f;
		float minCentreZ = 1e9f, maxCentreZ = -1e9f;
		float minLookZ = 1e9f, maxLookZ = -1e9f;
		for (int i = 0; i < 360; i++) {
			g_frame = (UInt32)(400 + i);
			float t = i / 60.0f;
			float hz = 50.0f + 10.0f * std::sin(6.2831853f * 2.0f * t);
			g_horse.position = { 0, 300.0f * t, hz };
			//rider head bobs an extra +/-12u on top of horse terrain bounce
			g_eye = { 0, 300.0f * t, hz + 170.0f + 12.0f * std::sin(6.2831853f * 2.0f * t) };
			ChaseOrbit::Arm(horse, 0, 20, false, 0, false, 1.0f / 60.0f);
			NiVector3 anchor(0, 300.0f * t, hz + 200.0f);
			NiVector3 desired(0, 300.0f * t - 260.0f, hz + 200.0f);
			NiVector3 look(0, 300.0f * t + 100.0f, hz + 200.0f), centre;
			bool framed = false;
			assert(ChaseOrbit::Reshape(desired, anchor, look, centre, framed) && framed);
			ChaseOrbit::Aim(desired, look, true);
			if (i >= 240) {
				if (centre.z < minCentreZ) minCentreZ = centre.z;
				if (centre.z > maxCentreZ) maxCentreZ = centre.z;
				if (look.z < minLookZ) minLookZ = look.z;
				if (look.z > maxLookZ) maxLookZ = look.z;
			}
		}
		assert(maxCentreZ - minCentreZ < 5.5f);
		assert(maxLookZ - minLookZ < 6.0f);
		std::printf("PASS horse steady orbit: centre Z span %.2fu, aim Z span %.2fu (from 20u horse + 24u head bob)\n",
			maxCentreZ - minCentreZ, maxLookZ - minLookZ);
		ChaseOrbit::Disarm();
	}

	//2b. Horse outside STEADY: the aim point reaches the rider's head in the same frame, a rear is not trailed
	for (unsigned mode : { (unsigned)CameraMotionPolicy::kFull, (unsigned)CameraMotionPolicy::kReduced }) {
		Config horse;
		horse.cameraMotion = mode;
		horse.livingMount = 1;
		horse.camFrameAimHeight = 0.5f;
		float aimZ[2] = { 0, 0 };
		for (int i = 0; i < 2; i++) {
			g_frame = (UInt32)(800 + mode * 10 + i);
			g_horse.position = { 0, 0, 50.0f };
			g_eye = { 0, 0, 50.0f + (i ? 230.0f : 170.0f) };
			ChaseOrbit::Arm(horse, 0, 20, false, 0, false, 1.0f / 60.0f);
			NiVector3 point;
			assert(ChaseOrbit::AimPoint(point));
			aimZ[i] = point.z;
		}
		assert(std::fabs(aimZ[0] - (50.0f + 170.0f * 0.5f)) < 1e-3f);
		assert(std::fabs(aimZ[1] - (50.0f + 230.0f * 0.5f)) < 1e-3f);
		for (float bodyZ : {320.f, 225.f, 120.f}) {
			++g_frame;
			g_eye.z = bodyZ;
			ChaseOrbit::Arm(horse, 0, 20, false, 0, false, 1.0f / 60.0f, true);
			NiVector3 point;
			assert(ChaseOrbit::AimPoint(point) && std::fabs(point.z - aimZ[1]) < 1e-3f);
		}
		ChaseOrbit::Disarm();
	}

	{
		g_player.position = {-66630.7f,399.3f,8447.f};
		NiVector3 anchor(0,0,0), desired(-66690.2f,734.7f,81.8f), look(0,0,0);
		ChaseOrbit::ResumeHorse(20,260);
		ChaseOrbit::SampleFootAnchor(&g_player, anchor);
		assert(!ChaseOrbit::s_haveFootAnchor);
		assert(!ChaseOrbit::RestoreResumeAnchor(10,&g_player,anchor,desired,look));
		assert(ChaseOrbit::RestoreResumeAnchor(20,&g_player,anchor,desired,look));
		assert(anchor.z>8447 && look.z==anchor.z && std::fabs(desired.z-anchor.z)<=260);
		assert(!ChaseOrbit::RestoreResumeAnchor(20,&g_player,anchor,desired,look));
		ChaseOrbit::Disarm();
	}
	for (int side : {-1, 1}) {
		Config horse;
		horse.livingMount = 1;
		horse.cameraMotion = CameraMotionPolicy::kFull;
		g_horse.position = {50, 90, 100};
		g_player.position = {50, 90, 180};
		g_eye = {50, 90, 280};
		NiVector3 landing(side * 48.f, -20.f, 0);
		if (side == 1) ChaseOrbit::SampleFootAnchor(&g_player, {50, 90, 275});
		for (int frame = 0; frame <= 60; ++frame) {
			float w = frame / 60.f;
			++g_frame;
			ChaseOrbit::Arm(horse, 0, 20, false, 0, false, 1.f / 60, true, w, &landing);
			float nativeZ = side == 1 ? 275.f - 80.f * w : 275.f;
			NiVector3 anchor(50, 90, nativeZ), desired(50, -30, nativeZ), look(50, 190, nativeZ), centre;
			bool framed = false;
			assert(ChaseOrbit::Reshape(desired, anchor, look, centre, framed));
			assert(std::fabs(centre.z - (nativeZ + (195.f - nativeZ) * w)) < .01f);
			assert(desired.z >= 195.f - .01f);
			assert(std::fabs(desired.x - (50 + side * 48 * w)) < .01f);
			ChaseOrbit::Aim(desired, look);
			if (frame == 60) {
				assert(framed && std::fabs(desired.z - 195) < .01f);
				assert(std::fabs(look.x - desired.x) < .01f && std::fabs(look.z - desired.z) < .01f && look.y > desired.y);
			}
		}
		ChaseOrbit::Disarm();
	}

	//3. Fixed-wing and VTOL aircraft are excluded from steadyChase levelling/spring
	{
		Config plane, vertibird;
		plane.cameraMotion = CameraMotionPolicy::kSteady;
		plane.fixedWing = 1;
		vertibird.cameraMotion = CameraMotionPolicy::kSteady;
		vertibird.hoverBike = 1;
		vertibird.hoverRigidFlight = 1;
		vertibird.rotorcraftPresentation = 1;
		assert(!ChaseOrbit::FromConfig(plane).steadyChase);
		assert(!ChaseOrbit::FromConfig(vertibird).steadyChase);
	}

	//4. AnchorLift branch does not set framed=true in non-steady modes
	{
		Config ride;
		ride.cameraMotion = CameraMotionPolicy::kFull;
		SteadyFrame::g_anchorLift = true;
		g_frame = 900;
		ChaseOrbit::Arm(ride, 0, 10, false, 0, false, 1.0f / 60.0f);
		NiVector3 anchor(0, 0, 100), desired(0, -250, 100), look(0, 100, 100), centre;
		bool framed = true;
		assert(ChaseOrbit::Reshape(desired, anchor, look, centre, framed));
		assert(!framed);
		assert(std::fabs(centre.z - 107.0f) < 1e-3f);
		SteadyFrame::g_anchorLift = false;
		ChaseOrbit::Disarm();
	}

	//5. EyeFollowAlpha is framerate-independent across 30, 60 and 120 fps
	{
		auto stepOneSec = [](int fps) {
			float v = 0, dt = 1.0f / fps;
			for (int i = 0; i < fps; i++) v += (100.0f - v) * ChaseOrbit::EyeFollowAlpha(dt);
			return v;
		};
		float v30 = stepOneSec(30), v60 = stepOneSec(60), v120 = stepOneSec(120);
		assert(std::fabs(v30 - v120) < 0.05f && std::fabs(v60 - v120) < 0.05f);
	}

	std::puts("PASS ChaseOrbit steady integration: vehicles, tanks, horses, aircraft exclusion, AnchorLift, EyeFollowAlpha");
	return 0;
}
'''

with TemporaryDirectory(prefix="steady-chase-") as tmp:
    for name, src in [("policy", policy_test), ("saddle", saddle_test), ("orbit", orbit_test)]:
        cpp = Path(tmp) / f"{name}.cpp"
        exe = Path(tmp) / name
        cpp.write_text(src)
        for mode, flags in [("opt", ["-O2"]), ("san", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])]:
            out = Path(tmp) / f"{name}-{mode}"
            res = subprocess.run(
                ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", *flags,
                 "-I", str(ROOT), str(cpp), "-o", str(out)],
                capture_output=True, text=True
            )
            if res.returncode != 0:
                sys.stderr.write(f"BUILD FAIL {name} {mode}:\n{res.stderr}\n")
                sys.exit(res.returncode)
            run = subprocess.run([str(out)], capture_output=True, text=True)
            sys.stdout.write(run.stdout)
            if run.returncode != 0:
                sys.stderr.write(run.stderr)
                sys.exit(run.returncode)
print("PASS SteadyChaseHarness")
