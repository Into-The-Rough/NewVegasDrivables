#include "../dynamics/CanonicalPose.h"

#include <cmath>
#include <cstdio>

using namespace CanonicalPose;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tol = 0.001f)
{
	return std::fabs(a - b) <= tol;
}

static bool NearVec(const Vec3& a, const Vec3& b, float tol)
{
	return Near(a.x, b.x, tol) && Near(a.y, b.y, tol) && Near(a.z, b.z, tol);
}

//shortest signed gap, so a heading that lands just under a full turn still matches zero
static bool NearAngle(float a, float b, float tol)
{
	float d = a - b;
	while (d > 3.14159265f) d -= 6.28318531f;
	while (d < -3.14159265f) d += 6.28318531f;
	return std::fabs(d) <= tol;
}

static void Mul3(const float* a, const float* b, float* out)
{
	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 3; c++)
			out[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
}

static void MatFromYPR(float yaw, float pitch, float roll, float* out)
{
	float cz = std::cos(yaw), sz = std::sin(yaw);
	float cy = std::cos(pitch), sy = std::sin(pitch);
	float cx = std::cos(roll), sx = std::sin(roll);
	float z[9] = { cz,-sz,0, sz,cz,0, 0,0,1 };
	float y[9] = { cy,0,sy, 0,1,0, -sy,0,cy };
	float x[9] = { 1,0,0, 0,cx,-sx, 0,sx,cx };
	float zy[9];
	Mul3(z, y, zy);
	Mul3(zy, x, out);
}

static Vec3 MatVec(const float* m, const Vec3& v)
{
	Vec3 out;
	out.x = m[0] * v.x + m[1] * v.y + m[2] * v.z;
	out.y = m[3] * v.x + m[4] * v.y + m[5] * v.z;
	out.z = m[6] * v.x + m[7] * v.y + m[8] * v.z;
	return out;
}

static Vec3 MatTVec(const float* m, const Vec3& v)
{
	Vec3 out;
	out.x = m[0] * v.x + m[3] * v.y + m[6] * v.z;
	out.y = m[1] * v.x + m[4] * v.y + m[7] * v.z;
	out.z = m[2] * v.x + m[5] * v.y + m[8] * v.z;
	return out;
}

static Vec3 Make(float x, float y, float z)
{
	Vec3 v; v.x = x; v.y = y; v.z = z; return v;
}

//an upright shell yawed to heading h, columns forward/left/up
static void UprightShellMatrix(float h, float* out)
{
	float s = std::sin(h), c = std::cos(h);
	out[0] = s; out[1] = -c; out[2] = 0;
	out[3] = c; out[4] = s;  out[5] = 0;
	out[6] = 0; out[7] = 0;  out[8] = 1;
}

static float* PoseField(PoseV3& p, int i)
{
	switch (i) {
	case 0: return &p.shell.position.x;
	case 1: return &p.shell.position.y;
	case 2: return &p.shell.position.z;
	case 3: return &p.shell.rotation.x;
	case 4: return &p.shell.rotation.y;
	case 5: return &p.shell.rotation.z;
	case 6: return &p.shell.rotation.w;
	case 7: return &p.modelOffsetInShell.x;
	case 8: return &p.modelOffsetInShell.y;
	case 9: return &p.modelOffsetInShell.z;
	case 10: return &p.actorAnchorInShell.x;
	case 11: return &p.actorAnchorInShell.y;
	case 12: return &p.actorAnchorInShell.z;
	case 13: return &p.supportNormalInShell.x;
	case 14: return &p.supportNormalInShell.y;
	case 15: return &p.supportNormalInShell.z;
	case 16: return &p.supportPlaneOffsetInShell;
	default: return &p.wheelLocalZ[i - 17];
	}
}

static PoseV3 CleanPose()
{
	PoseV3 p;
	p.shell.position = Make(1204.5f, -880.25f, 3312.0f);
	p.shell.rotation = HavokBody::Rotation();
	p.modelOffsetInShell = Make(-1.5f, 0.25f, 12.0f);
	p.actorAnchorInShell = Make(0, 0, -18.0f);
	p.supportNormalInShell = Make(0, 0, 1.0f);
	p.supportPlaneOffsetInShell = -30.0f;
	for (int w = 0; w < 4; w++) p.wheelLocalZ[w] = -14.5f;
	p.wheelMask = 0x0F;
	p.supportMode = kSupport_Wheels;
	return p;
}

static GeometryInputs BaseGeometry()
{
	GeometryInputs in;
	in.baseFormLow = 0x0021B1;
	in.proxyLow = 0x0021B2;
	in.parkedProxyLow = 0x0021B3;
	in.frontDistance = 120.0f;
	in.rearDistance = 140.0f;
	in.halfTrack = 38.5f;
	in.wheelRadF = 17.25f;
	in.wheelRadR = 17.25f;
	in.restLenF = 22.0f;
	in.restLenR = 24.0f;
	in.travelF = 12.0f;
	in.travelR = 13.0f;
	in.tandemRear = 0;
	in.assetRevision = 3;
	in.bindingRevision = 1;
	return in;
}

static GeometryInputs MutateGeometry(GeometryInputs in, int field)
{
	switch (field) {
	case 0: in.baseFormLow += 1; break;
	case 1: in.proxyLow += 1; break;
	case 2: in.parkedProxyLow += 1; break;
	case 3: in.frontDistance += 1.0f; break;
	case 4: in.rearDistance += 1.0f; break;
	case 5: in.halfTrack += 1.0f; break;
	case 6: in.wheelRadF += 1.0f; break;
	case 7: in.wheelRadR += 1.0f; break;
	case 8: in.restLenF += 1.0f; break;
	case 9: in.restLenR += 1.0f; break;
	case 10: in.travelF += 1.0f; break;
	case 11: in.travelR += 1.0f; break;
	case 12: in.tandemRear += 1; break;
	case 13: in.assetRevision += 1; break;
	default: in.bindingRevision += 1; break;
	}
	return in;
}

static GeometryInputs WobbleGeometry(GeometryInputs in, int field)
{
	switch (field) {
	case 0: in.frontDistance += 0.004f; break;
	case 1: in.rearDistance += 0.004f; break;
	case 2: in.halfTrack += 0.004f; break;
	case 3: in.wheelRadF += 0.004f; break;
	case 4: in.wheelRadR += 0.004f; break;
	case 5: in.restLenF += 0.004f; break;
	case 6: in.restLenR += 0.004f; break;
	case 7: in.travelF += 0.004f; break;
	default: in.travelR += 0.004f; break;
	}
	return in;
}

static StanceEvidence StandingEvidence()
{
	StanceEvidence e;
	RootFromYaw(0.6f, e.chassisWorld9);
	e.chassisWorldPos = Make(500.0f, -220.0f, 4360.0f);
	e.actorWorldPos = Make(500.0f, -220.0f, 4342.0f);
	e.actorYaw = 0.6f;
	for (int w = 0; w < 4; w++) {
		e.wheelLocalZ[w] = -14.5f;
		e.wheelClearance[w] = 0.2f;
		e.wheelMeasured[w] = true;
	}
	e.wheelMask = 0x0F;
	for (int i = 0; i < 4; i++)
		e.cornerWorld[i] = Make(500.0f + ((i & 1) ? 60.0f : -60.0f),
			-220.0f + ((i & 2) ? 40.0f : -40.0f), 4342.0f);
	e.supportDatum = 4342.0f;
	e.supportValid = true;
	return e;
}

//on its side: shell forward is world +y, shell left is world +z, so the up axis lies flat
static StanceEvidence RolledEvidence(float actorZ)
{
	StanceEvidence e;
	const float shell9[9] = { 0,0,1, 1,0,0, 0,1,0 };
	ModelFromShellMatrix(shell9, e.chassisWorld9);
	e.chassisWorldPos = Make(100.0f, 200.0f, 4030.0f);
	e.actorWorldPos = Make(100.0f, 200.0f, actorZ);
	for (int i = 0; i < 4; i++)
		e.cornerWorld[i] = Make(100.0f + ((i & 1) ? 60.0f : -60.0f),
			200.0f + ((i & 2) ? 40.0f : -40.0f), 4000.0f);
	e.supportDatum = actorZ;
	e.supportValid = true;
	return e;
}

int main()
{
	const float poses[4][3] = {
		{ 0.9f, 0, 0 },
		{ 2.3f, 0.35f, 0 },
		{ -1.1f, 0, 0.6f },
		{ 2.2f, 0.12f, 2.9f }
	};
	//the binding is an axis relabel, so it must invert exactly at any attitude
	{
		bool ok = true;
		for (int i = 0; i < 4; i++) {
			float model[9], shell[9], back[9];
			MatFromYPR(poses[i][0], poses[i][1], poses[i][2], model);
			ShellFromModelMatrix(model, shell);
			ModelFromShellMatrix(shell, back);
			for (int k = 0; k < 9; k++) ok = ok && Near(model[k], back[k], 1e-6f);
		}
		Check(ok, "binding round trip");
	}
	//the shipped driven path is the reference, not a re-derivation
	{
		bool ok = true;
		const float identity[9] = { 1,0,0, 0,1,0, 0,0,1 };
		for (int i = 0; i < 4; i++) {
			float model[9], shell[9], shipped[9];
			MatFromYPR(poses[i][0], poses[i][1], poses[i][2], model);
			ShellFromModelMatrix(model, shell);
			HavokBody::BodyMatrixFromLean(model, identity, shipped);
			for (int k = 0; k < 9; k++) ok = ok && Near(shell[k], shipped[k], 1e-6f);
		}
		Check(ok, "binding equals shipped lean path");
	}
	//model forward becomes shell forward and model right becomes shell right
	{
		const float model[9] = { 1,0,0, 0,1,0, 0,0,1 };
		float shell[9];
		ShellFromModelMatrix(model, shell);
		Vec3 fwd = MatVec(shell, Make(1, 0, 0));
		Vec3 left = MatVec(shell, Make(0, 1, 0));
		Check(NearVec(fwd, Make(0, 1, 0), 1e-6f) && NearVec(left, Make(-1, 0, 0), 1e-6f),
			"binding axis roles");
	}
	{
		const float headings[6] = { 0, 0.7f, 1.5707963f, 3.0f, 4.7f, 6.0f };
		bool ok = true;
		for (int i = 0; i < 6; i++) {
			float m[9];
			UprightShellMatrix(headings[i], m);
			HavokBody::Rotation q = HavokBody::RotationFromMatrix(m);
			ok = ok && NearAngle(HeadingFromShell(q), headings[i], 0.001f);
		}
		Check(ok, "heading from shell quaternion");
	}
	//quaternion rotation and the matrix it converts to must be the same operator
	{
		bool ok = true;
		uint32_t seed = 12345u;
		for (int i = 0; i < 24; i++) {
			float c[4];
			for (int k = 0; k < 4; k++) {
				seed = seed * 1664525u + 1013904223u;
				c[k] = (float)((seed >> 8) & 0xFFFF) / 32768.0f - 1.0f;
			}
			float len = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2] + c[3] * c[3]);
			if (len < 0.2f) continue;
			HavokBody::Rotation q;
			q.x = c[0] / len; q.y = c[1] / len; q.z = c[2] / len; q.w = c[3] / len;
			float m[9];
			HavokBody::MatrixFromRotation(q, m);
			Vec3 v = Make(37.5f - i, 12.0f + i * 2.0f, -21.5f + i);
			ok = ok && NearVec(RotateByQuat(q, v), MatVec(m, v), 0.001f);
			ok = ok && NearVec(RotateByQuatInverse(q, v), MatTVec(m, v), 0.001f);
		}
		Check(ok, "quaternion rotation matches matrix");
	}
	{
		bool ok = true;
		for (int i = 0; i < 4; i++) {
			float m[9];
			MatFromYPR(poses[i][0], poses[i][1], poses[i][2], m);
			RigidPose shell;
			shell.position = Make(120.5f, -80.25f, 45.0f);
			shell.rotation = HavokBody::RotationFromMatrix(m);
			Vec3 local = Make(70.0f, -30.0f, 25.0f);
			Vec3 world = WorldFromShell(shell, local);
			ok = ok && NearVec(ShellFromWorld(shell, world), local, 0.0001f);
			Vec3 point = Make(90.0f, -140.0f, 61.0f);
			ok = ok && NearVec(WorldFromShell(shell, ShellFromWorld(shell, point)), point, 0.0001f);
		}
		Check(ok, "shell space round trip");
	}
	//walker synthesis must be the exact inverse of the projection the consumers use
	{
		bool ok = true;
		for (int i = 0; i < 4; i++) {
			float m[9];
			MatFromYPR(poses[i][0], poses[i][1], poses[i][2], m);
			RigidPose shell;
			shell.position = Make(340.0f, -212.5f, 78.0f);
			shell.rotation = HavokBody::RotationFromMatrix(m);
			Vec3 offset = Make(-2.5f, 1.25f, 14.0f);
			Vec3 chassisPos = ChassisWorldFromShell(shell, offset);
			float shell9[9], chassis9[9];
			HavokBody::MatrixFromRotation(shell.rotation, shell9);
			ModelFromShellMatrix(shell9, chassis9);
			RigidPose back = ShellFromPresentation(chassis9, chassisPos, offset);
			ok = ok && NearVec(back.position, shell.position, 0.001f);
			float dot = back.rotation.x * shell.rotation.x + back.rotation.y * shell.rotation.y
				+ back.rotation.z * shell.rotation.z + back.rotation.w * shell.rotation.w;
			ok = ok && std::fabs(dot) > 0.9999f;
		}
		Check(ok, "presentation synthesis inverts projection");
	}
	{
		float slope = 10.0f * 3.14159265f / 180.0f;
		Vec3 worldNormal = Make(std::sin(slope), 0, std::cos(slope));
		Vec3 alongSlope = Make(std::cos(slope), 0, -std::sin(slope));
		Vec3 across = Make(0, 1, 0);
		Vec3 base = Make(100.0f, 50.0f, 20.0f);
		float worldOffset = worldNormal.x * base.x + worldNormal.y * base.y
			+ worldNormal.z * base.z;
		Vec3 corners[4];
		for (int i = 0; i < 4; i++) {
			float a = (i & 1) ? 60.0f : -60.0f;
			float b = (i & 2) ? 40.0f : -40.0f;
			corners[i] = Make(base.x + a * alongSlope.x + b * across.x,
				base.y + a * alongSlope.y + b * across.y,
				base.z + a * alongSlope.z + b * across.z);
		}
		float m[9];
		UprightShellMatrix(0.9f, m);
		RigidPose shell;
		shell.position = Make(100.0f, 50.0f, 21.5f);
		shell.rotation = HavokBody::RotationFromMatrix(m);
		Vec3 normalInShell;
		float offsetInShell = 0;
		bool fitted = SupportPlaneInShell(shell, corners, 4, normalInShell, offsetInShell);
		Vec3 expectNormal = RotateByQuatInverse(shell.rotation, worldNormal);
		float expectOffset = worldOffset - (worldNormal.x * shell.position.x
			+ worldNormal.y * shell.position.y + worldNormal.z * shell.position.z);
		Check(fitted && NearVec(normalInShell, expectNormal, 0.0005f)
			&& Near(offsetInShell, expectOffset, 0.005f), "sloped support plane in shell space");
		Vec3 onPlane = ShellFromWorld(shell, corners[0]);
		Check(Near(SupportClearance(normalInShell, offsetInShell, onPlane), 0, 0.005f),
			"on-plane clearance zero");
		Vec3 liftedWorld = Make(corners[0].x + 5.0f * worldNormal.x,
			corners[0].y + 5.0f * worldNormal.y, corners[0].z + 5.0f * worldNormal.z);
		Vec3 lifted = ShellFromWorld(shell, liftedWorld);
		Check(Near(SupportClearance(normalInShell, offsetInShell, lifted), 5.0f, 0.005f),
			"lifted point clearance");
	}
	{
		RigidPose shell;
		Vec3 n;
		float off = 0;
		Vec3 pair[2] = { Make(0, 0, 0), Make(10, 0, 0) };
		Check(!SupportPlaneInShell(shell, pair, 2, n, off), "two points rejected");
		Vec3 line[3] = { Make(-30, -20, 5), Make(0, 0, 5), Make(45, 30, 5) };
		Check(!SupportPlaneInShell(shell, line, 3, n, off), "collinear points rejected");
		Vec3 bad[4] = { Make(-30, -20, 0), Make(30, -20, 0), Make(30, 20, 0),
			Make(-30, std::nanf(""), 0) };
		Check(!SupportPlaneInShell(shell, bad, 4, n, off), "nan point rejected");
		Vec3 same[3] = { Make(5, 5, 5), Make(5, 5, 5), Make(5, 5, 5) };
		Check(!SupportPlaneInShell(shell, same, 3, n, off), "coincident points rejected");
		Check(!SupportPlaneInShell(shell, nullptr, 4, n, off), "null points rejected");
	}
	{
		GeometryInputs base = BaseGeometry();
		uint32_t hash = GeometrySignature(base);
		Check(hash == GeometrySignature(BaseGeometry()), "signature stable");
		bool ok = true;
		for (int f = 0; f < 15; f++)
			ok = ok && GeometrySignature(MutateGeometry(base, f)) != hash;
		Check(ok, "every geometry field changes the signature");
		bool stable = true;
		for (int f = 0; f < 9; f++)
			stable = stable && GeometrySignature(WobbleGeometry(base, f)) == hash;
		Check(stable, "float wobble keeps the signature");
		GeometryInputs zeroed;
		Check(GeometrySignature(zeroed) != 2166136261u, "zero fields still hashed");
	}
	{
		Check(ValidateFinite(CleanPose()) == kPass, "clean pose accepted");
		bool ok = true;
		for (int f = 0; f < 23; f++) {
			PoseV3 p = CleanPose();
			*PoseField(p, f) = std::nanf("");
			ok = ok && ValidateFinite(p) == kFail;
		}
		Check(ok, "nan in any pose float rejected");
		PoseV3 shrunk = CleanPose();
		shrunk.shell.rotation.w = 0.5f;
		Check(ValidateFinite(shrunk) == kFail, "denormalised quaternion rejected");
		PoseV3 far = CleanPose();
		far.shell.position.z = 2.0e8f;
		Check(ValidateFinite(far) == kFail, "runaway position rejected");
		PoseV3 wide = CleanPose();
		wide.actorAnchorInShell.y = 6000.0f;
		Check(ValidateFinite(wide) == kFail, "runaway actor anchor rejected");
		PoseV3 unknown = CleanPose();
		unknown.supportMode = 2;
		Check(ValidateFinite(unknown) == kFail, "unknown support mode rejected");
		PoseV3 rolled = CleanPose();
		rolled.supportMode = kSupport_Body;
		rolled.supportNormalInShell = Make(0, 0.5f, 0.5f);
		Check(ValidateFinite(rolled) == kFail, "rolled non-unit support normal rejected");
		rolled.supportNormalInShell = Make(0, 0.70710678f, 0.70710678f);
		Check(ValidateFinite(rolled) == kPass, "rolled unit support normal accepted");
	}
	{
		float clearance[6] = { 0.4f, -0.3f, 0.1f, 0.2f, 0, 0 };
		bool measured[6] = { true, true, true, true, false, false };
		Check(ValidateWheelClearance(clearance, measured, 0x0F, 1.0f) == kPass,
			"wheel clearances within tolerance");
		clearance[2] = 3.5f;
		Check(ValidateWheelClearance(clearance, measured, 0x0F, 1.0f) == kFail,
			"single wheel out of tolerance fails");
		clearance[2] = 0.1f;
		measured[1] = false;
		Check(ValidateWheelClearance(clearance, measured, 0x0F, 1.0f) == kUnmeasurable,
			"unmeasured wheel defers");
		clearance[3] = -4.0f;
		Check(ValidateWheelClearance(clearance, measured, 0x0F, 1.0f) == kFail,
			"failure beats deferral");
		clearance[0] = 9.0f;
		measured[1] = true;
		Check(ValidateWheelClearance(clearance, measured, 0x0F, 1.0f) == kFail,
			"early failure beats later deferral");
		clearance[0] = 0.4f;
		clearance[3] = 0.2f;
		clearance[4] = 40.0f;
		Check(ValidateWheelClearance(clearance, measured, 0x03, 1.0f) == kPass,
			"wheels outside the mask ignored");
		Check(ValidateWheelClearance(clearance, measured, 0, 1.0f) == kFail, "empty mask fails");
		Check(ValidateWheelClearance(clearance, measured, 0x40, 1.0f) == kFail,
			"mask beyond six wheels fails");
		clearance[1] = std::nanf("");
		Check(ValidateWheelClearance(clearance, measured, 0x03, 1.0f) == kFail,
			"nan clearance fails");
		clearance[1] = -0.3f;
		Check(ValidateWheelClearance(clearance, measured, 0x03, std::nanf("")) == kFail,
			"nan tolerance fails");
		Check(ValidateWheelClearance(nullptr, measured, 0x03, 1.0f) == kFail,
			"missing clearance array fails");
	}
	{
		PoseV3 rolled = CleanPose();
		rolled.supportMode = kSupport_Body;
		rolled.supportNormalInShell = Make(0, 1.0f, 0);
		rolled.supportPlaneOffsetInShell = -25.0f;
		rolled.actorAnchorInShell = Make(0, -5.0f, 0);
		Check(ValidateSupportMode(rolled, 18.0f) == kPass, "rolled anchor clears the capsule");
		Check(ValidateSupportMode(rolled, 22.0f) == kFail, "rolled anchor below the capsule");
		rolled.actorAnchorInShell = Make(0, -30.0f, 0);
		Check(ValidateSupportMode(rolled, 1.0f) == kFail, "rolled anchor inside the support");
		PoseV3 upright = CleanPose();
		upright.actorAnchorInShell = Make(0, 0, -400.0f);
		Check(ValidateSupportMode(upright, 25.0f) == kPass, "wheel support always passes");
		upright.supportNormalInShell = Make(std::nanf(""), 0, 0);
		Check(ValidateSupportMode(upright, 25.0f) == kPass, "wheel support ignores plane fields");
		PoseV3 nan = CleanPose();
		nan.supportMode = kSupport_Body;
		nan.supportPlaneOffsetInShell = std::nanf("");
		Check(ValidateSupportMode(nan, 5.0f) == kFail, "nan support plane fails");
		PoseV3 body = CleanPose();
		body.supportMode = kSupport_Body;
		Check(ValidateSupportMode(body, std::nanf("")) == kFail, "nan capsule extent fails");
		PoseV3 unknown = CleanPose();
		unknown.supportMode = 3;
		Check(ValidateSupportMode(unknown, 5.0f) == kFail, "unknown support mode fails");
	}
	//the staged parked root is MakeZRotation(refYaw), so its model column 1 must be the
	//game heading direction and the shell it binds to must read back that same heading
	{
		const float headings[6] = { 0, 0.7f, 1.5707963f, 3.0f, 4.7f, 6.0f };
		bool faces = true, reads = true, upright = true;
		for (int i = 0; i < 6; i++) {
			float root[9], shell[9], reference[9];
			RootFromYaw(headings[i], root);
			Vec3 fwd = MatVec(root, Make(0, 1.0f, 0));
			faces = faces && NearVec(fwd,
				Make(std::sin(headings[i]), std::cos(headings[i]), 0), 1e-6f);
			ShellFromModelMatrix(root, shell);
			reads = reads
				&& NearAngle(HavokBody::FrameFromMatrix(shell).heading, headings[i], 0.001f);
			UprightShellMatrix(headings[i], reference);
			for (int k = 0; k < 9; k++) upright = upright && Near(shell[k], reference[k], 1e-6f);
		}
		Check(faces, "yawed root faces the game heading");
		Check(reads, "yawed root reads back its heading through the binding");
		Check(upright, "yawed root binds to the upright shell frame");
	}
	{
		bool renders = true, shipped = true;
		for (int i = 0; i < 4; i++) {
			float root[9], target[9], lean[9], back[9], body[9], direct[9];
			RootFromYaw(poses[i][0], root);
			MatFromYPR(poses[i][0], poses[i][1], poses[i][2], target);
			LeanFromChassisWorld(root, target, lean);
			Mul3(root, lean, back);
			for (int k = 0; k < 9; k++) renders = renders && Near(back[k], target[k], 1e-5f);
			HavokBody::BodyMatrixFromLean(root, lean, body);
			ShellFromModelMatrix(target, direct);
			for (int k = 0; k < 9; k++) shipped = shipped && Near(body[k], direct[k], 1e-5f);
		}
		Check(renders, "lean renders the chassis target under the staged root");
		Check(shipped, "lean feeds the shipped body matrix path");
		float root[9], lean[9];
		const float identity[9] = { 1,0,0, 0,1,0, 0,0,1 };
		RootFromYaw(1.3f, root);
		LeanFromChassisWorld(root, root, lean);
		bool none = true;
		for (int k = 0; k < 9; k++) none = none && Near(lean[k], identity[k], 1e-6f);
		Check(none, "lean is identity when the target is the root");
	}
	{
		bool anchored = true, rebuilds = true, captures = true;
		for (int i = 0; i < 4; i++) {
			float model[9], shell9[9];
			MatFromYPR(poses[i][0], poses[i][1], poses[i][2], model);
			ShellFromModelMatrix(model, shell9);
			PoseV3 p = CleanPose();
			p.shell.rotation = HavokBody::RotationFromMatrix(shell9);
			p.actorAnchorInShell = Make(1.5f, -2.0f, -18.0f);
			V2Projection v;
			ProjectV2(p, v);
			anchored = anchored && NearVec(v.refPosition,
				WorldFromShell(p.shell, p.actorAnchorInShell), 0.001f);
			float root[9], live9[9], live[9], rebuilt[9];
			RootFromYaw(v.refYaw, root);
			HavokBody::MatrixFromRotation(p.shell.rotation, live9);
			ModelFromShellMatrix(live9, live);
			Mul3(root, v.leanLocal9, rebuilt);
			for (int k = 0; k < 9; k++) rebuilds = rebuilds && Near(rebuilt[k], live[k], 1e-4f);
			//the legacy capture reads the body rotation back out of root and lean
			float body[9];
			HavokBody::BodyMatrixFromLean(root, v.leanLocal9, body);
			HavokBody::Rotation q = HavokBody::RotationFromMatrix(body);
			float dot = q.x * v.bodyRotation.x + q.y * v.bodyRotation.y
				+ q.z * v.bodyRotation.z + q.w * v.bodyRotation.w;
			captures = captures && std::fabs(dot) > 0.9999f;
		}
		Check(anchored, "v2 reference position is the anchor world point");
		Check(rebuilds, "v2 root and lean rebuild the chassis world rotation");
		Check(captures, "v2 lean feeds back the same body rotation");
	}
	{
		StanceEvidence e = StandingEvidence();
		PoseV3 syn = SynthesisePose(e, nullptr, 0xABCD1234u);
		RigidPose live = syn.shell;
		PoseV3 fromLive = SynthesisePose(e, &live, 0xABCD1234u);
		Check(NearVec(fromLive.shell.position, syn.shell.position, 0.0001f)
			&& NearVec(fromLive.modelOffsetInShell, syn.modelOffsetInShell, 0.0001f)
			&& NearVec(fromLive.actorAnchorInShell, syn.actorAnchorInShell, 0.0001f),
			"live and synthesised shells agree");
		Check(NearVec(syn.modelOffsetInShell, Make(0, 0, 0), 0.001f),
			"the synthesised shell carries no model offset");
		Check(syn.geometrySignature == 0xABCD1234u && syn.wheelMask == 0x0F
			&& Near(syn.wheelLocalZ[3], -14.5f, 1e-6f), "wheel and signature fields copied");
		Check(syn.supportMode == kSupport_Wheels, "upright evidence keeps wheel support");
		Check(NearVec(WorldFromShell(syn.shell, syn.actorAnchorInShell), e.actorWorldPos, 0.001f),
			"the actor anchor projects back to the world actor point");
		RigidPose dropped = syn.shell;
		dropped.position.z -= 12.0f;
		PoseV3 offset = SynthesisePose(e, &dropped, 0);
		Check(NearVec(WorldFromShell(offset.shell, offset.modelOffsetInShell), e.chassisWorldPos,
			0.001f) && Near(offset.modelOffsetInShell.z, 12.0f, 0.001f),
			"an offset live shell lands in the model offset");
	}
	{
		StanceEvidence e = StandingEvidence();
		PoseV3 p = SynthesisePose(e, nullptr, 0);
		Check(NearVec(p.supportNormalInShell,
			RotateByQuatInverse(p.shell.rotation, Make(0, 0, 1.0f)), 0.001f)
			&& Near(SupportClearance(p.supportNormalInShell, p.supportPlaneOffsetInShell,
				ShellFromWorld(p.shell, e.cornerWorld[0])), 0, 0.005f),
			"flat corners fit the support plane");
		StanceEvidence cold = e;
		cold.supportValid = false;
		PoseV3 unfit = SynthesisePose(cold, nullptr, 0);
		Check(NearVec(unfit.supportNormalInShell, Make(0, 0, 0), 1e-6f)
			&& Near(unfit.supportPlaneOffsetInShell, 0, 1e-6f),
			"invalid support evidence leaves the plane empty");
		StanceEvidence line = StandingEvidence();
		for (int i = 0; i < 4; i++)
			line.cornerWorld[i] = Make(500.0f + i * 30.0f, -220.0f + i * 20.0f, 4342.0f);
		PoseV3 collinear = SynthesisePose(line, nullptr, 0);
		ValidateReason reason = kReason_None;
		Check(NearVec(collinear.supportNormalInShell, Make(0, 0, 0), 1e-6f)
			&& ValidateStance(line, collinear, Tolerances(), &reason) == kPass,
			"a failed corner fit still stands on its wheels");
	}
	{
		const Tolerances tol;
		StanceEvidence e = StandingEvidence();
		PoseV3 pose = SynthesisePose(e, nullptr, 1);
		ValidateReason reason = kReason_Wheels;
		Check(ValidateStance(e, pose, tol, &reason) == kPass && reason == kReason_None,
			"a settled upright stance passes");
		PoseV3 broken = pose;
		broken.shell.position.x = std::nanf("");
		Check(ValidateStance(e, broken, tol, &reason) == kFail && reason == kReason_NotFinite,
			"a non-finite pose fails");
		StanceEvidence transient = e;
		transient.transientsActive = true;
		transient.motionSettled = false;
		Check(ValidateStance(transient, pose, tol, &reason) == kFail
			&& reason == kReason_Transients, "a transient capture is rejected, not deferred");
		StanceEvidence moving = e;
		moving.motionSettled = false;
		Check(ValidateStance(moving, pose, tol, &reason) == kUnmeasurable
			&& reason == kReason_Motion, "live motion defers");
		StanceEvidence away = e;
		away.supportDatum += 20.0f;
		Check(ValidateStance(away, pose, tol, &reason) == kFail && reason == kReason_Anchor,
			"an anchor off the support datum fails");
		Tolerances loose;
		loose.anchorWindow = std::nanf("");
		Check(ValidateStance(e, pose, loose, &reason) == kFail && reason == kReason_Anchor,
			"a nan anchor window fails");
		StanceEvidence biased = e;
		biased.wheelClearance[2] = -16.0f;
		biased.wheelClearance[3] = -16.0f;
		Check(ValidateStance(biased, pose, tol, &reason) == kPass && reason == kReason_None,
			"a rig with fixed rear bone bias passes on its front wheels");
		StanceEvidence ratchet = e;
		ratchet.wheelClearance[0] = 52.0f;
		ratchet.wheelClearance[1] = 64.0f;
		Check(ValidateStance(ratchet, pose, tol, &reason) == kFail && reason == kReason_Wheels,
			"a runaway wheel spread fails even with grounded wheels");
		StanceEvidence cold = e;
		cold.supportValid = false;
		Check(ValidateStance(cold, pose, tol, &reason) == kUnmeasurable
			&& reason == kReason_Support, "missing support evidence defers");
		StanceEvidence nanDatum = e;
		nanDatum.supportDatum = std::nanf("");
		Check(ValidateStance(nanDatum, pose, tol, &reason) == kUnmeasurable
			&& reason == kReason_Support, "a nan support datum defers");
		StanceEvidence high = e;
		high.wheelClearance[1] = 30.0f;
		Check(ValidateStance(high, pose, tol, &reason) == kPass && reason == kReason_None,
			"one high wheel is bias, not a failure");
		StanceEvidence buried = e;
		for (int w = 0; w < 4; w++) buried.wheelClearance[w] = -19.0f;
		Check(ValidateStance(buried, pose, tol, &reason) == kFail && reason == kReason_Wheels,
			"every wheel below the envelope is buried");
		StanceEvidence missing = e;
		for (int w = 0; w < 4; w++) missing.wheelMeasured[w] = false;
		Check(ValidateStance(missing, pose, tol, &reason) == kUnmeasurable
			&& reason == kReason_Wheels, "no measured wheel defers");
		StanceEvidence buriedPartial = buried;
		buriedPartial.wheelMeasured[3] = false;
		Check(ValidateStance(buriedPartial, pose, tol, &reason) == kFail
			&& reason == kReason_Wheels, "buried beats an unmeasured wheel");
		StanceEvidence nanClr = e;
		nanClr.wheelClearance[0] = std::nanf("");
		Check(ValidateStance(nanClr, pose, tol, &reason) == kFail && reason == kReason_Wheels,
			"a non-finite clearance fails");
		StanceEvidence air = e;
		for (int w = 0; w < 4; w++) air.wheelClearance[w] = 28.0f;
		Check(ValidateStance(air, pose, tol, &reason) == kFail && reason == kReason_AllAirborne,
			"every wheel airborne fails");
		StanceEvidence partial = air;
		partial.wheelMeasured[3] = false;
		Check(ValidateStance(partial, pose, tol, &reason) == kFail
			&& reason == kReason_AllAirborne, "airborne beats an unmeasured wheel");
		StanceEvidence oneDown = air;
		oneDown.wheelClearance[2] = 0.1f;
		Check(ValidateStance(oneDown, pose, tol, &reason) == kPass && reason == kReason_None,
			"one grounded wheel clears the airborne envelope");
		StanceEvidence noRig = e;
		noRig.wheelMask = 0;
		for (int w = 0; w < 6; w++) noRig.wheelClearance[w] = 90.0f;
		PoseV3 noRigPose = SynthesisePose(noRig, nullptr, 1);
		Check(ValidateStance(noRig, noRigPose, tol, &reason) == kPass && reason == kReason_None,
			"a rig without wheels decides on the anchor alone");
		noRig.supportDatum += 20.0f;
		Check(ValidateStance(noRig, noRigPose, tol, &reason) == kFail && reason == kReason_Anchor,
			"a rig without wheels still fails a bad anchor");
	}
	{
		const Tolerances tol;
		ValidateReason reason = kReason_None;
		StanceEvidence rolled = RolledEvidence(4015.0f);
		Check(SynthesisePose(rolled, nullptr, 1).supportMode == kSupport_Body,
			"a body-down shell synthesises rolled support");
		for (int w = 0; w < 4; w++) {
			rolled.wheelClearance[w] = 90.0f;
			rolled.wheelMeasured[w] = true;
		}
		rolled.wheelMask = 0x0F;
		PoseV3 rolledPose = SynthesisePose(rolled, nullptr, 1);
		Check(ValidateStance(rolled, rolledPose, tol, &reason) == kPass
			&& reason == kReason_None, "rolled support skips the wheel checks");
		StanceEvidence buried = RolledEvidence(4005.0f);
		PoseV3 buriedPose = SynthesisePose(buried, nullptr, 1);
		Check(ValidateStance(buried, buriedPose, tol, &reason) == kFail
			&& reason == kReason_Rolled, "a rolled anchor inside the support fails");
		StanceEvidence cold = rolled;
		cold.supportValid = false;
		Check(ValidateStance(cold, rolledPose, tol, &reason) == kPass && reason == kReason_None,
			"rolled support survives missing ground evidence");
	}
	printf(failures ? "HARNESS FAIL (%d)\n" : "HARNESS PASS\n", failures);
	return failures ? 1 : 0;
}
