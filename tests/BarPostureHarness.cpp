#include "../dynamics/BarPostureCore.h"
#include <cstdio>

using namespace BarPostureCore;

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

struct ChestCase {
	Vec3 shoulderL, shoulderR, side, forward;
	float yaw, roll;
};

struct CollarCase {
	Vec3 chestUp, collar, toGrip;
	float reach, arm;
	Mat3 turn;
};

struct ArmCase {
	Vec3 shoulder, elbow, wrist;
	Mat3 collar, upper, fore, cap;
};

//logged poses of the bmx rider and what the page's prototype solved from them
namespace {
	//Idle: frame 8794
	const ChestCase kIdleChest = {{-8.814500f, 13.130900f, 83.019900f}, {16.732400f, 3.886700f, 78.841100f}, {-0.889227f, 0.457466f, 0.000000f}, {0.457466f, 0.889227f, -0.000000f}, -0.127949f, -0.076309f};
	const CollarCase kIdleCollarL = {{0.239530f, 0.469660f, 0.849730f}, {-0.991340f, 0.042063f, 0.124399f}, {-9.283200f, 34.523400f, -17.350300f}, 38.915283f, 35.492268f, {{{0.953515f, 0.276650f, -0.119430f}, {-0.267165f, 0.959475f, 0.089690f}, {0.139415f, -0.053572f, 0.988798f}}}};
	const CollarCase kIdleCollarR = {{0.239530f, 0.469660f, 0.849730f}, {0.782648f, -0.599981f, -0.165786f}, {34.425800f, 11.179700f, -16.433000f}, 34.502499f, 35.492268f, {{{0.961077f, -0.256764f, 0.102021f}, {0.261813f, 0.964303f, -0.039640f}, {-0.088205f, 0.064813f, 0.993977f}}}};
	const ArmCase kIdleArmL = {{-6.431600f, 19.193400f, 78.700900f}, {-11.994349f, 29.872362f, 66.190468f}, {-6.957338f, 47.180990f, 64.270525f}, {{{-0.783070f, -0.620530f, 0.041670f}, {0.573890f, -0.695150f, 0.432910f}, {-0.239670f, 0.362920f, 0.900470f}}}, {{{-0.320370f, -0.670610f, -0.669064f}, {0.615062f, -0.684431f, 0.391497f}, {-0.720457f, -0.286082f, 0.631735f}}}, {{{0.277872f, -0.692469f, -0.665801f}, {0.954764f, 0.122692f, 0.270876f}, {-0.105875f, -0.710947f, 0.695232f}}}, {{{0.999990f, -0.000008f, 0.000014f}, {-0.000016f, 0.300529f, -0.953784f}, {-0.000004f, 0.953779f, 0.300539f}}}};
	const ArmCase kIdleArmR = {{18.044900f, 6.779300f, 77.484400f}, {30.416095f, 8.219702f, 65.385983f}, {42.363738f, 21.808789f, 64.270787f}, {{{0.890300f, -0.221770f, -0.397730f}, {-0.360760f, -0.876470f, -0.318820f}, {-0.277900f, 0.427330f, -0.860330f}}}, {{{0.712475f, -0.208310f, -0.670072f}, {0.082940f, -0.923227f, 0.375175f}, {-0.696781f, -0.322887f, -0.640499f}}}, {{{0.659018f, 0.496782f, -0.564684f}, {0.749605f, -0.495225f, 0.439157f}, {-0.061485f, -0.712707f, -0.698759f}}}, {{{0.999998f, -0.000001f, -0.000008f}, {-0.000008f, 0.216009f, 0.976389f}, {-0.000001f, -0.976378f, 0.216020f}}}};
	//Turn: frame 2130
	const ChestCase kTurnChest = {{44.605500f, -6.140600f, 72.746200f}, {18.576200f, -11.072300f, 80.071000f}, {0.979050f, 0.203620f, 0.000000f}, {0.203620f, -0.979050f, 0.000000f}, 0.017807f, 0.104720f};
	const CollarCase kTurnCollarL = {{0.378390f, -0.627960f, 0.680070f}, {0.859150f, 0.463903f, -0.216000f}, {12.369100f, -7.220700f, -34.866700f}, 34.846603f, 35.492268f, {{{0.956768f, 0.157433f, 0.244622f}, {-0.185988f, 0.977638f, 0.098273f}, {-0.223633f, -0.139480f, 0.964668f}}}};
	const CollarCase kTurnCollarR = {{0.378390f, -0.627960f, 0.680070f}, {-0.948465f, 0.121488f, 0.292668f}, {-34.757800f, -17.127000f, -23.725600f}, 40.651322f, 35.492268f, {{{0.956834f, -0.200158f, -0.210632f}, {0.174649f, 0.975546f, -0.133404f}, {0.232186f, 0.090872f, 0.968439f}}}};
	const ArmCase kTurnArmL = {{44.183600f, -7.654300f, 69.679500f}, {51.036051f, -6.981394f, 53.739582f}, {47.319058f, -18.573960f, 40.306567f}, {{{0.815670f, -0.019360f, 0.578190f}, {0.358910f, 0.800780f, -0.479510f}, {-0.453730f, 0.598640f, 0.660120f}}}, {{{0.394677f, 0.632928f, 0.666052f}, {0.038743f, 0.712800f, -0.700317f}, {-0.917993f, 0.302211f, 0.256821f}}}, {{{-0.205013f, 0.730434f, 0.651471f}, {-0.639477f, 0.403962f, -0.654165f}, {-0.740978f, -0.550694f, 0.384283f}}}, {{{0.999971f, -0.000016f, -0.000022f}, {-0.000009f, 0.950417f, -0.311065f}, {-0.000026f, 0.311052f, 0.950425f}}}};
	const ArmCase kTurnArmR = {{20.089800f, -16.582000f, 71.209900f}, {8.246248f, -19.265885f, 58.799808f}, {-5.523019f, -29.564858f, 53.058177f}, {{{-0.820110f, -0.546280f, 0.170310f}, {-0.338100f, 0.702740f, 0.625980f}, {-0.461640f, 0.455790f, -0.761010f}}}, {{{-0.682095f, 0.247062f, 0.688258f}, {-0.154558f, 0.871227f, -0.465910f}, {-0.714750f, -0.424162f, -0.556075f}}}, {{{-0.759543f, -0.184287f, 0.623801f}, {-0.568105f, 0.655003f, -0.498236f}, {-0.316777f, -0.732796f, -0.602208f}}}, {{{1.000006f, -0.000006f, -0.000004f}, {-0.000001f, -0.463874f, 0.885892f}, {0.000007f, -0.885888f, -0.463872f}}}};
}

static float Worst(const Mat3& a, const Mat3& b)
{
	float worst = 0;
	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 3; c++) worst = std::fmax(worst, std::fabs(a.m[r][c] - b.m[r][c]));
	return worst;
}

static bool Rotation(const Mat3& a)
{
	Mat3 unit = Mul(Transposed(a), a);
	Vec3 x = Column(a, 0), y = Column(a, 1), z = Column(a, 2);
	return Worst(unit, AboutX(0)) < 1e-4f && Dot(Cross(x, y), z) > 0.999f;
}

static void TestChest(const ChestCase& t, const char* name)
{
	Chest c = Square(t.shoulderL, t.shoulderR, t.side, t.forward, {0, 0, 1});
	std::printf("%s yaw %.4f/%.4f roll %.4f/%.4f\n", name, c.yaw, t.yaw, c.roll, t.roll);
	Check(std::fabs(c.yaw - t.yaw) < 1e-3f && std::fabs(c.roll - t.roll) < 1e-3f, name);
	Check(std::fabs(c.yaw) <= kChestYawLimit && std::fabs(c.roll) <= kChestRollLimit, "chest turn stays inside its bounds");
}

static void TestCollar(const CollarCase& t, const char* name)
{
	Collar out;
	Mat3 turn = CollarTurn(t.chestUp, t.collar, t.toGrip, t.reach, t.arm, out);
	std::printf("%s turn %.4f lift %.4f worst %.5f\n", name, out.turn, out.lift, Worst(turn, t.turn));
	Check(Worst(turn, t.turn) < 2e-3f && Rotation(turn), name);
	Check(std::fabs(out.turn) <= kCollarLimit + 1e-6f && out.lift >= kLiftDown - 1e-6f && out.lift <= kLiftUp + 1e-6f, "collar turn stays inside its bounds");
}

static void TestArm(const ArmCase& t, bool left, const char* name)
{
	Mat3 upper, fore;
	bool ok = ArmFrames(t.shoulder, t.elbow, t.wrist, left, upper, fore);
	Mat3 local = Mul(Transposed(upper), fore);
	//the forearm leaves the upper arm's axis toward the hinge angle and turns about nothing else
	float hinge = std::atan2(local.m[2][0], local.m[1][0]);
	std::printf("%s hinge %.4f upper %.5f fore %.5f cap %.5f\n", name, hinge, Worst(upper, t.upper), Worst(fore, t.fore), Worst(CapLocal(t.collar, upper, left), t.cap));
	Check(ok && Rotation(upper) && Rotation(fore), name);
	Check(std::fabs(hinge - (left ? kHingeAngle : -kHingeAngle)) < 1e-3f, "elbow folds on the clips' hinge");
	Check(Worst(upper, t.upper) < 2e-3f && Worst(fore, t.fore) < 2e-3f, "arm frames match the prototype");
	Check(Worst(CapLocal(t.collar, upper, left), t.cap) < 2e-3f, "shoulder cap matches the prototype");
	Vec3 along = Sub(t.elbow, t.shoulder);
	Normalize(along);
	Check(Dot(Column(upper, 0), along) > 0.9999f, "upper arm still runs shoulder to elbow");
}

int main()
{
	TestChest(kIdleChest, "idle chest");
	TestChest(kTurnChest, "leaning turn chest");
	TestCollar(kIdleCollarL, "idle collar left");
	TestCollar(kIdleCollarR, "idle collar right");
	TestCollar(kTurnCollarL, "leaning turn collar left");
	TestCollar(kTurnCollarR, "leaning turn collar right");
	TestArm(kIdleArmL, true, "idle arm left");
	TestArm(kIdleArmR, false, "idle arm right");
	TestArm(kTurnArmL, true, "leaning turn arm left");
	TestArm(kTurnArmR, false, "leaning turn arm right");

	Mat3 upper, fore;
	Check(!ArmFrames({0, 0, 0}, {10, 0, 0}, {20, 0, 0}, true, upper, fore), "a straight arm has no hinge plane and is left alone");
	Collar bent;
	CollarTurn(kIdleCollarL.chestUp, kIdleCollarL.collar, kIdleCollarL.toGrip, kIdleCollarL.arm * 0.7f, kIdleCollarL.arm, bent);
	Check(bent.turn == 0 && bent.lift == 0, "a well bent arm leaves its collar bone at rest");
	Check(std::fabs(TwistAboutX(AboutX(0.6f)) - 0.6f) < 1e-5f && std::fabs(TwistAboutX(AxisAngle({0, 1, 0}, 0.8f))) < 1e-5f, "twist reads the turn about x and none of a swing");
	Chest far = Square({0, 10, 5}, {0, -10, -5}, {0.5f, 0.866f, 0}, {0.866f, -0.5f, 0}, {0, 0, 1});
	Check(std::fabs(std::fabs(far.yaw) - kChestYawLimit) < 1e-6f && std::fabs(std::fabs(far.roll) - kChestRollLimit) < 1e-6f, "a chest far off the bars turns only to its bounds");
	return s_failures ? 1 : 0;
}
