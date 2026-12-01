#include "../dynamics/RecoveryPlacement.h"
#include "../dynamics/DynamicsCore.h"
#include <cstdio>
#include <limits>
#include <cstring>
#include <initializer_list>
#include "RecoveryRotation.inc"

struct NiVector3 { float x, y, z; };
struct NiMatrix33 { float cr[3][3]; };
namespace Drivables { NiVector3 SceneWorldAngles(const NiMatrix33&); }
#include "RecoveryAngles.inc"

static unsigned failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) ++failures;
}
static bool Near(float a, float b) { return std::fabs(a - b) < 0.0001f; }

int main()
{
	using namespace RecoveryPlacement;
	float m[3][4] = {};
	Check(GroundRotation(0, 0, 0, m) && Near(m[0][0], 0) && Near(m[0][1], 1)
		&& Near(m[1][0], -1) && Near(m[2][2], 1), "north heading maps native local x to north, y to west");
	Check(GroundRotation(1.57079633f, 0, 0, m) && Near(m[0][0], 1) && Near(m[0][1], 0)
		&& Near(m[1][1], 1), "east heading is the native identity orientation");
	Check(GroundRotation(3.14159265f, 0, 0, m) && Near(m[0][1], -1), "south heading preserves the nose direction");
	Check(GroundRotation(4.71238898f, 0, 0, m) && Near(m[0][0], -1), "west heading preserves the nose direction");
	float ground[5] = { 100, 160, 20, 80, 90 };
	DrivingDynamics::RecoveryGroundFit fit;
	{
		float logged[5] = {5304.9f, 5283.3f, 5270.4f, 5237.8f, 5243.3f};
		Check(DrivingDynamics::FitRecoveryGround(logged, 121.422f, 121.422f, 66.985f, .24f, 18, fit)
				&& std::fabs(fit.roughness - 2.75f) < .01f,
			"old rusty wheel plane is usable despite the logged 30.8-unit hollow beneath its centre");
		float hollow[5] = {100, 100, 100, 100, 40};
		Check(DrivingDynamics::FitRecoveryGround(hollow, 100, 100, 60, .24f, 18, fit)
				&& Near(fit.height, 100) && Near(fit.roughness, 0),
			"a hollow beneath the chassis neither tilts nor lifts four supported wheels");
		hollow[4] = 112;
		Check(DrivingDynamics::FitRecoveryGround(hollow, 100, 100, 60, .24f, 18, fit)
				&& Near(fit.roughness, 12),
			"raised centre still contributes its full clearance requirement");
		hollow[4] = 130;
		Check(!DrivingDynamics::FitRecoveryGround(hollow, 100, 100, 60, .24f, 18, fit),
			"a centre ridge above the roughness limit is not a usable wheel-supported placement");
		hollow[4] = std::numeric_limits<float>::quiet_NaN();
		Check(!DrivingDynamics::FitRecoveryGround(hollow, 100, 100, 60, .24f, 18, fit),
			"centre evidence remains mandatory even though it is not a wheel");
		float twisted[5] = {120, 80, 80, 120, 40};
		Check(!DrivingDynamics::FitRecoveryGround(twisted, 100, 100, 60, .24f, 18, fit)
				&& Near(fit.roughness, 20),
			"diagonal wheel twist cannot hide behind a low centre sample");
		float missingWheel[5] = {0, 100, 100, 100, 40};
		Check(!DrivingDynamics::FitRecoveryGround(missingWheel, 100, 100, 60, .24f, 18, fit),
			"a low wheel contact still rejects an unsupported corner");
		float asymmetric[5] = {124, 136, 94, 106, 70};
		Check(DrivingDynamics::FitRecoveryGround(asymmetric, 150, 50, 60, .24f, 18, fit)
				&& Near(fit.height, 107.5f) && Near(fit.roughness, 0),
			"unequal axle distances retain the wheel-plane origin height over a hollow");
	}
	Check(!DrivingDynamics::FitRecoveryGround(ground, 100, 100, 60, 0.24f, 18, fit),
		"regression fixture was rejected by the old fourteen-degree gate");
	Check(DrivingDynamics::FitRecoveryGround(ground, 100, 100, 60, kMaximumTilt, 18, fit)
		&& GroundRotation(0, fit.pitch, fit.roll, m), "same coherent moderate slope now has an upright pose");
	//z = 90 + 0.5*x + 0.4*y; both native tangent axes must lie in that plane
	Check(Near(m[0][2], 0.5f * m[0][0] + 0.4f * m[0][1])
		&& Near(m[1][2], 0.5f * m[1][0] + 0.4f * m[1][1]), "body underside is parallel to the measured ground");
	Check(FlightQuery::ValidCastRotation(&m[0][0]) && Near(m[0][0], 0),
		"slope pose is right-handed orthonormal and retains horizontal heading");
	float z = 0;
	Check(SeatHeight(fit.height, fit.roughness, -40, m[2][2], z)
		&& Near((z - fit.height) * m[2][2] - 40, kClearance),
		"native local shape minimum keeps two units of plane-normal clearance");
	Check(z < fit.maximum + 2 + 40, "sloping placement no longer floats above the highest corner");
	bool cornersClear = true;
	for (float x : { -120.0f, 120.0f }) for (float y : { -70.0f, 70.0f }) {
		float wx = m[0][0] * x + m[1][0] * y - m[2][0] * 40;
		float wy = m[0][1] * x + m[1][1] * y - m[2][1] * 40;
		float wz = z + m[0][2] * x + m[1][2] * y - m[2][2] * 40;
		cornersClear = cornersClear && wz > 90 + 0.5f * wx + 0.4f * wy;
	}
	Check(cornersClear, "long hull corners stay above the plane, including outside the wheel samples");
	Check(SeatHeight(100, 0, -40, 1, z) && Near(z, 142), "flat support retains local origin correction");
	Check(SeatHeight(100, 6, -40, 1, z) && Near(z, 148), "roughness adds bounded vertical clearance");
	Check(!GroundRotation(0, 0.62f, 0, m), "over-limit slope rejected");
	Check(!GroundRotation(0, 0.6f, 0.6f, m), "combined pitch and roll cannot bypass total slope limit");
	Check(!GroundRotation(0, std::numeric_limits<float>::quiet_NaN(), 0, m), "invalid plane rejected");
	Check(!SeatHeight(100, 0, -40, 0, z), "sideways plane cannot yield a placement");
	Check(!SeatHeight(100, 0, std::numeric_limits<float>::infinity(), 1, z), "invalid shape bound rejected");
	GroundRotation(0.7f, 0.3f, -0.15f, m);
	NiMatrix33 scene;
	for (unsigned r = 0; r < 3; ++r) for (unsigned c = 0; c < 3; ++c) scene.cr[r][c] = m[c][r];
	auto a = Drivables::SceneWorldAngles(scene);
	//native 0xA59540 is Rx(-x)*Ry(-y)*Rz(-z), verified from PC instructions
	float cx = std::cos(a.x), sx = std::sin(a.x), cy = std::cos(a.y), sy = std::sin(a.y);
	float cz = std::cos(a.z), sz = std::sin(a.z);
	float native[9] = { cy*cz, cy*sz, -sy, sx*sy*cz-cx*sz, sx*sy*sz+cx*cz, sx*cy,
		cx*sy*cz+sx*sz, cx*sy*sz-sx*cz, cx*cy };
	bool roundtrip = true;
	for (unsigned r = 0; r < 3; ++r) for (unsigned c = 0; c < 3; ++c)
		roundtrip = roundtrip && Near(native[r*3+c], scene.cr[r][c]);
	Check(roundtrip, "reference angle extraction preserves the native xyz matrix contract");
	m[0][0] *= 2; m[0][1] *= 2; m[0][2] *= 2;
	Check(!FlightQuery::ValidCastRotation(&m[0][0]), "cast refuses scaled axes");
	GroundRotation(0, 0, 0, m); m[1][0] = 1;
	Check(!FlightQuery::ValidCastRotation(&m[0][0]), "cast refuses a reflected basis");
	GroundRotation(0, 0, 0, m); m[2][2] = std::numeric_limits<float>::quiet_NaN();
	Check(!FlightQuery::ValidCastRotation(&m[0][0]), "cast refuses nonfinite orientation");
	FlightShell::CastResult hit;
	hit.valid = hit.startOverlap = true; hit.startNormal.z = 1;
	Check(CanLift(hit), "small floor-only overlap can try the bounded lift");
	hit.rejectMask = FlightShell::kReject_SteepNormal;
	Check(!CanLift(hit), "a shallow wall contact vetoes lifting even when the deepest contact is floor");
	hit.rejectMask = FlightShell::kReject_ClutterRoot;
	Check(!CanLift(hit), "dynamic or unknown overlap cannot be escaped by lifting");
	hit.rejectMask = 0; hit.trafficVeto = true;
	Check(!CanLift(hit), "traffic cannot be escaped by lifting");
	hit.trafficVeto = false; hit.valid = false;
	Check(!CanLift(hit), "unavailable query is not permission to retry higher");
	hit.valid = true; hit.hasObstruction = true; hit.obstructionNormal.z = -1;
	Check(!CanLift(hit), "ceiling contact vetoes lifting");
	return failures ? 1 : 0;
}
