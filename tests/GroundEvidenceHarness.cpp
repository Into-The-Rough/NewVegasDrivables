#include "../dynamics/GroundEvidence.h"
#include "../dynamics/RiderIK.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <initializer_list>

#define __thiscall
struct NiVector3 { float x, y, z; };
struct NiMatrix33 { float cr[3][3]; };
struct NiTransform {
	NiMatrix33 rotate;
	NiVector3 translate;
	float scale = 1;
};
struct NiAVObject { struct { NiMatrix33 rotate; NiVector3 translate; } m_transformWorld; };
struct TESObjectREFR { unsigned refID = 0xFF002505; };
struct Session {
	unsigned char hkGroundRejectLogs = 0;
	struct { float fGndZ[4] = {}; } springs;
};
static Session session;
static Session* s_cur = &session;
static struct { bool oneBody = true; } s_cfg;
static float s_hkSunkTime = 0;
static float (&s_fGndZ)[4] = session.springs.fGndZ;
static bool s_fPhHit[4] = {};
static NiMatrix33 s_seatedRiderRotation, s_seatedRiderAxisCorrection;
static NiVector3 s_seatedRiderSeatLocal, s_seatedRiderWorld;
static bool s_seatedRiderWorldValid;
static unsigned despawns, spawns, logs;
static NiVector3 velocity;
static void Log(const char*, ...) { ++logs; }
static void HkDespawnProxy() { ++despawns; velocity = {}; }
static void HkSpawnProxy(TESObjectREFR*, bool capture) { assert(!capture); ++spawns; }
static void Multiply(NiMatrix33* a, NiMatrix33* out, NiMatrix33* b)
{
	NiMatrix33 result = {};
	for (unsigned row = 0; row < 3; ++row)
		for (unsigned col = 0; col < 3; ++col)
			for (unsigned k = 0; k < 3; ++k)
				result.cr[row][col] += a->cr[row][k] * b->cr[k][col];
	*out = result;
}
static auto kAddr_MatrixMultiply = &Multiply;
namespace SupportRide {
	static bool OffLevel() { return false; }
}
static TESObjectREFR s_vehicle;
static TESObjectREFR* ResolveVehicleRef() { return &s_vehicle; }
namespace BucketLoader {
	static bool SeatPose(TESObjectREFR*, NiTransform&, bool = false) { return false; }
}
#include <RiderGroundImplementation.inc>
#include <DriverGroundTargetImplementation.inc>
#include <SunkRecoveryImplementation.inc>

static bool Near(float a, float b) { return std::fabs(a - b) < 0.02f; }
static void Reset()
{
	session = {};
	s_hkSunkTime = 0;
	despawns = spawns = logs = 0;
	s_cfg.oneBody = true;
	velocity = { 2.9f, -28.6f, -2.66f };
	s_seatedRiderAxisCorrection = { { {1,0,0}, {0,1,0}, {0,0,1} } };
	s_seatedRiderSeatLocal = { -15, 8, 25 };
	s_seatedRiderWorldValid = false;
	for (unsigned w = 0; w < 4; ++w) {
		s_fGndZ[w] = 100;
		s_fPhHit[w] = true;
	}
}

int main()
{
	using namespace GroundEvidence;
	TESObjectREFR vehicle;
	Reset();
	for (unsigned mask = 0; mask < 16; ++mask) {
		unsigned count = 0;
		float lowest = kNoGround;
		for (unsigned w = 0; w < 4; ++w) {
			s_fGndZ[w] = 100 + 10 * w;
			s_fPhHit[w] = (mask & (1u << w)) != 0;
			if (s_fPhHit[w]) {
				if (!count++) lowest = s_fGndZ[w];
			}
		}
		Sample ground = Read(s_fGndZ, s_fPhHit);
		assert(ground.count == count && ground.lowest == lowest);
		assert(RiderGroundZ() == lowest);
		assert(Sunk(ground, 0) == (mask == 15));
	}
	Reset();
	for (float invalid : { kNoGround, 90000.0f, -90000.0f,
		std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() }) {
		s_fGndZ[0] = invalid;
		Sample ground = Read(s_fGndZ, s_fPhHit);
		assert(ground.count == 3 && ground.lowest == 100 && !Sunk(ground, 0));
	}
	Reset();
	Sample ground = Read(s_fGndZ, s_fPhHit);
	assert(!Sunk(ground, 40) && Sunk(ground, 39.9f));
	for (float invalidDt : { 0.0f, -0.1f, std::numeric_limits<float>::quiet_NaN(),
		std::numeric_limits<float>::infinity() }) {
		s_hkSunkTime = 0.39f;
		assert(AdvanceRecovery(s_hkSunkTime, ground, 0, invalidDt, false) == kNone);
		assert(s_hkSunkTime == 0);
	}
	s_hkSunkTime = std::numeric_limits<float>::quiet_NaN();
	assert(AdvanceRecovery(s_hkSunkTime, ground, 0, 0.01f, false) == kNone);
	assert(Near(s_hkSunkTime, 0.01f));

	Reset();
	NiAVObject frame = { { s_seatedRiderAxisCorrection, { 96714, -1060, 3494.6f } } };
	const float cliff[] = { 3532.1f, 3514.6f, 3531.5f, 3514.7f };
	for (unsigned w = 0; w < 4; ++w) { s_fGndZ[w] = cliff[w]; s_fPhHit[w] = false; }
	for (bool oneBody : { false, true }) {
		s_cfg.oneBody = oneBody;
		for (unsigned tick = 0; tick < 3000; ++tick) {
			frame.m_transformWorld.translate.z = 3494.6f - tick * 0.8f;
			assert(!HkRecoverSunk(&vehicle, frame.m_transformWorld.translate.z, 0.016f));
			BuildSeatedRiderTarget(&frame);
			assert(s_seatedRiderWorldValid);
			assert(Near(s_seatedRiderWorld.z, frame.m_transformWorld.translate.z + 25));
			assert(Near(s_seatedRiderWorld.x, 96699) && Near(s_seatedRiderWorld.y, -1052));
			assert(s_hkSunkTime == 0 && despawns == 0 && spawns == 0 && logs == 0);
			assert(velocity.x == 2.9f && velocity.y == -28.6f && velocity.z == -2.66f);
		}
	}
	float ankleFloor;
	assert(!RiderIK::AnkleFloor(RiderGroundZ(), ankleFloor));

	//the target follows the frame on fresh ground, the pelvis floor lifts the drawn rider (SeatedGroundHarness)
	for (unsigned w = 0; w < 4; ++w) { s_fGndZ[w] = -2100.2f; s_fPhHit[w] = true; }
	frame.m_transformWorld.translate.z = -2140;
	BuildSeatedRiderTarget(&frame);
	assert(Near(s_seatedRiderWorld.z, -2115));
	assert(RiderIK::AnkleFloor(RiderGroundZ(), ankleFloor) && Near(ankleFloor, -2092.2f));
	frame.m_transformWorld.translate.z = -2070;
	BuildSeatedRiderTarget(&frame);
	assert(Near(s_seatedRiderWorld.z, -2045));
	//inverted, the target keeps the frame offset and takes no ground floor
	frame.m_transformWorld.rotate = { { {1,0,0}, {0,-1,0}, {0,0,-1} } };
	frame.m_transformWorld.translate.z = -2100;
	BuildSeatedRiderTarget(&frame);
	assert(Near(s_seatedRiderWorld.z, -2125));
	for (unsigned w = 0; w < 4; ++w) s_fPhHit[w] = false;
	BuildSeatedRiderTarget(&frame);
	assert(Near(s_seatedRiderWorld.z, -2125));

	Reset();
	//even with fresh penetration evidence, a onebody must never be parked/readopted here
	for (unsigned tick = 0; tick < 3000; ++tick)
		assert(!HkRecoverSunk(&vehicle, 0, 0.016f));
	assert(logs == 1 && despawns == 0 && spawns == 0);
	assert(velocity.y == -28.6f && velocity.z == -2.66f);
	for (unsigned episode = 0; episode < 20; ++episode) {
		assert(!HkRecoverSunk(&vehicle, 100, 0.016f));
		for (unsigned tick = 0; tick < 40; ++tick)
			assert(!HkRecoverSunk(&vehicle, 0, 0.016f));
	}
	assert(logs == kReportLimit && session.hkGroundRejectLogs == kReportLimit);

	Reset();
	s_cfg.oneBody = false;
	for (unsigned tick = 0; tick < 20; ++tick)
		assert(!HkRecoverSunk(&vehicle, 0, 0.016f));
	s_fPhHit[2] = false;
	assert(!HkRecoverSunk(&vehicle, 0, 0.016f) && s_hkSunkTime == 0);
	s_fPhHit[2] = true;
	for (unsigned tick = 0; tick < 20; ++tick)
		assert(!HkRecoverSunk(&vehicle, 0, 0.016f));
	assert(despawns == 0 && spawns == 0);
	bool recovered = false;
	for (unsigned tick = 0; tick < 10 && !recovered; ++tick)
		recovered = HkRecoverSunk(&vehicle, 0, 0.016f);
	assert(recovered && despawns == 1 && spawns == 1 && s_hkSunkTime == 0);
	std::puts("ground evidence: stale cliff cannot lift rider or reset motion; fresh landing floors, sustained legacy recovery and bounded onebody reports retained");
}
