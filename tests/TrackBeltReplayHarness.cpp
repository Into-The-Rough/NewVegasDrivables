//a tank, the m26 unless --profile names another tracked section, driven at full throttle onto a bank (flat,
//slope, flat) in the pitch plane. its two axle pairs are the production spring law, travel stop core and probe
//envelope with each ray dropped through its support's running face, its belt stations the production belt stops
//on rays at their running faces, its drive the production solver applied as a horizontal velocity change, its
//hull the shipped driving hull's side outline on impulse contacts with coulomb friction. the axle column is the
//probe the in-game traces up to tester_tank_20261121 were recorded with, a ray dropped from the axle
#include "../dynamics/DynamicsCore.h"
#include "../dynamics/GroundHitSelection.h"
#include "../dynamics/HavokBody.h"
#include "../dynamics/PatchContactInput.h"
#include "../dynamics/PatchDynamicsStep.h"
#include "../dynamics/RestingSuspension.h"
#include "../dynamics/TrackBelt.h"
#include "../dynamics/TrackBeltStops.h"
#include "../dynamics/TravelStopCore.h"
#include "../dynamics/TyrePatch.h"
#include "../drivables/ConfigKeys.h"
#include "../drivables/ProfileConfig.h"
#include "TrackBeltHull.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace DrivingDynamics;

void Log(const char*, ...) {}

constexpr float kUnits = 70.0f;
constexpr float kGravity = 9.81f;
constexpr float kFrame = 1.0f / 60.0f;
//one havok step after each frame's plugin impulses, as at the log's 60-75 fps
constexpr int kSubsteps = 1;
constexpr int kIterations = 24;
constexpr float kContactMargin = 1.0f / kUnits;
constexpr float kPenetrationSlop = 0.3f / kUnits;
constexpr float kBaumgarte = 0.2f;
//drivables/VehicleRecovery.h:15-16
constexpr float kContactFullOvertravel = 18.0f;
constexpr float kContactReleaseOvertravel = 70.0f;
//probe ray reach above and below its origin, drivables/SceneQueries.h:54-55
constexpr float kProbeAbove = 120.0f;
constexpr float kProbeBelow = 350.0f;
//ride datum of drivables/RoadSupportRuntime.cpp:115, the body origin on the ground at the spring equilibrium
constexpr float kRide = 0.0f;

static int failures = 0;
//m/s of slip along a held station's grip the solve may leave, its passes' convergence
constexpr float kGripSlip = 1.0e-3f;
static int s_gripRows = 0, s_gripWrong = 0;
static float s_gripAlong = 0;

static std::string Trim(const std::string& text)
{
	std::size_t first = text.find_first_not_of(" \t\r\n");
	if (first == std::string::npos) return {};
	return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

static bool LoadProfile(const char* name, Drivables::Config& c, Parameters& p)
{
	std::ifstream stream("config/NewVegasDrivables.ini");
	std::string line;
	bool inside = false, found = false;
	while (std::getline(stream, line)) {
		line = Trim(line);
		if (line.empty() || line[0] == ';' || line[0] == '#') continue;
		if (line.front() == '[' && line.back() == ']') {
			inside = line.substr(1, line.size() - 2) == name;
			found |= inside;
			continue;
		}
		std::size_t equals = line.find('=');
		if (!inside || equals == std::string::npos) continue;
		Drivables::ApplyKey(c, Trim(line.substr(0, equals)), Trim(line.substr(equals + 1)), true);
	}
	if (!found) return false;
	c = Drivables::FinishLoadedProfile(name, c);
	p = Drivables::BuildDynamicsParameters(c);
	return true;
}

//drivables/HavokPhysics.cpp:1900 HkAxles
static void Axles(const Drivables::Config& c, float& front, float& rear, float& half)
{
	front = c.dynamicsFrontDistance > 0.5f ? c.dynamicsFrontDistance : 120.0f;
	rear = c.dynamicsRearDistance > 0.5f ? c.dynamicsRearDistance : 90.0f;
	half = c.dynamicsHalfTrack > 0.5f ? c.dynamicsHalfTrack : (c.probeHalfWidth > 0.5f ? c.probeHalfWidth : 4.0f);
}

//Drivables.cpp:847
static float Remap(float v, float inA, float inB, float outA, float outB)
{
	float t = (v - inA) / (inB - inA);
	if (t < 0) t = 0;
	else if (t > 1.0f) t = 1.0f;
	return outA + (outB - outA) * t;
}

enum Route {
	kClimb,
	kDescend,
	kReverseClimb
};

static const char* RouteName(int route)
{
	if (route == kClimb) return "climb";
	return route == kDescend ? "descend" : "reverse-up";
}

//game units, x rising
struct Terrain {
	std::vector<float> x, z;
	float bankLow = 0, bankHigh = 0;

	float Height(float px) const
	{
		if (px <= x.front()) return z.front();
		for (std::size_t i = 1; i < x.size(); i++)
			if (px <= x[i]) return z[i - 1] + (z[i] - z[i - 1]) * (px - x[i - 1]) / (x[i] - x[i - 1]);
		return z.back();
	}

	//the face a vertical ray at px strikes, upward
	void Normal(float px, float& nx, float& nz) const
	{
		std::size_t i = 1;
		while (i + 1 < x.size() && px > x[i]) i++;
		float dx = x[i] - x[i - 1], dz = z[i] - z[i - 1], length = std::sqrt(dx * dx + dz * dz);
		nx = -dz / length;
		nz = dx / length;
	}
};

//a circular arc of radius r turning the ground from slope a to slope b about the corner at (cx, cz)
static void Fillet(std::vector<float>& x, std::vector<float>& z, float cx, float cz, float a, float b, float r)
{
	float tangent = r * std::tan(std::fabs(b - a) * 0.5f);
	float sx = cx - tangent * std::cos(a), sz = cz - tangent * std::sin(a);
	int pieces = (int)std::ceil(std::fabs(b - a) * 57.2958f / 1.0f);
	if (pieces < 1) pieces = 1;
	float side = b > a ? 1.0f : -1.0f;
	float ox = sx - side * r * std::sin(a), oz = sz + side * r * std::cos(a);
	for (int i = 0; i <= pieces; i++) {
		float t = a + (b - a) * i / pieces;
		x.push_back(ox + side * r * std::sin(t));
		z.push_back(oz - side * r * std::cos(t));
	}
}

//a smooth hill, its toe and crest rounded to radius r
static Terrain Hill(float angleDeg, float height, float r)
{
	float a = angleDeg * 0.0174533f, run = height / std::tan(a);
	Terrain t;
	t.x = {-6000.0f};
	t.z = {0.0f};
	Fillet(t.x, t.z, 0, 0, 0, a, r);
	Fillet(t.x, t.z, run, height, a, 0, r);
	t.x.push_back(6000.0f);
	t.z.push_back(height);
	t.bankLow = 0;
	t.bankHigh = t.x[t.x.size() - 2];
	return t;
}

//a sharp ridge falling away at the angle to either side of x 0
static Terrain Ridge(float angleDeg)
{
	float s = std::tan(angleDeg * 0.0174533f);
	Terrain t;
	t.x = {-6000.0f, 0.0f, 6000.0f};
	t.z = {-6000.0f * s, 0.0f, -6000.0f * s};
	t.bankLow = t.bankHigh = 1e9f;
	return t;
}

//a crest with a flat top of the given width, its sides falling at 45 degrees to the ground height below
static Terrain Mesa(float width, float height)
{
	Terrain t;
	float half = width * 0.5f;
	t.x = {-6000.0f, -half - height, -half, half, half + height, 6000.0f};
	t.z = {-height, -height, 0.0f, 0.0f, -height, -height};
	t.bankLow = t.bankHigh = 1e9f;
	return t;
}

static Terrain Flat()
{
	Terrain t;
	t.x = {-6000.0f, 6000.0f};
	t.z = {0.0f, 0.0f};
	t.bankLow = t.bankHigh = 1e9f;
	return t;
}

//flat ground and a rock whose faces rise at the angle to its crest at x peak
static Terrain Rock(float angleDeg, float height, float peak)
{
	float run = height / std::tan(angleDeg * 0.0174533f);
	Terrain t;
	t.x = {-6000.0f, peak - run, peak, peak + run, 6000.0f};
	t.z = {0.0f, 0.0f, height, 0.0f, 0.0f};
	t.bankLow = t.bankHigh = 1e9f;
	return t;
}

//one uniform face rising at the angle everywhere
static Terrain Incline(float angleDeg)
{
	float s = std::tan(angleDeg * 0.0174533f);
	Terrain t;
	t.x = {-6000.0f, 6000.0f};
	t.z = {-6000.0f * s, 6000.0f * s};
	t.bankLow = t.bankHigh = 1e9f;
	return t;
}

//flat ground, a rounded foot into a lead slope 300 long, a sharp concave fold into the face, its crest rounded
static Terrain Fold(float leadDeg, float faceDeg, float height)
{
	float a = leadDeg * 0.0174533f, b = faceDeg * 0.0174533f;
	Terrain t;
	t.x = {-6000.0f};
	t.z = {0.0f};
	Fillet(t.x, t.z, 0, 0, 0, a, 400.0f);
	float foldX = 300.0f, foldZ = foldX * std::tan(a);
	t.x.push_back(foldX);
	t.z.push_back(foldZ);
	Fillet(t.x, t.z, foldX + (height - foldZ) / std::tan(b), height, b, 0, 150.0f);
	t.x.push_back(6000.0f);
	t.z.push_back(height);
	t.bankLow = 0;
	t.bankHigh = t.x[t.x.size() - 2];
	return t;
}

static Terrain Bank(float angleDeg, float height, float crest, bool mirror)
{
	float a = angleDeg * 0.0174533f, run = height / std::tan(a);
	std::vector<float> x{-6000.0f, 0.0f}, z{0.0f, 0.0f};
	if (crest > 0) {
		float tangent = crest * std::tan(a * 0.5f), cx = run + tangent, cz = height - crest;
		int pieces = (int)std::ceil(angleDeg / 3.0f);
		for (int i = 0; i <= pieces; i++) {
			float phi = 1.5707963f + a * (1.0f - (float)i / pieces);
			x.push_back(cx + crest * std::cos(phi));
			z.push_back(cz + crest * std::sin(phi));
		}
	} else {
		x.push_back(run);
		z.push_back(height);
	}
	x.push_back(6000.0f);
	z.push_back(height);
	Terrain t;
	t.bankLow = 0;
	t.bankHigh = x[x.size() - 2];
	if (!mirror) {
		t.x = x;
		t.z = z;
		return t;
	}
	for (std::size_t i = x.size(); i-- > 0;) {
		t.x.push_back(-x[i]);
		t.z.push_back(z[i]);
	}
	t.bankLow = -t.bankHigh;
	t.bankHigh = 0;
	return t;
}

//centre of mass state in metres, pitch nose up
struct Body {
	float x = 0, z = 0, pitch = 0, vx = 0, vz = 0, w = 0;
};

struct Hull {
	float mass = TrackBeltHull::kMass, inertia = TrackBeltHull::kPitchInertia;
	float comX = TrackBeltHull::kComX / kUnits, comZ = TrackBeltHull::kComZ / kUnits;
	float px[TrackBeltHull::kCount], pz[TrackBeltHull::kCount];
	float floorZ = 1e9f, floorFront = -1e9f, floorRear = 1e9f;

	Hull()
	{
		for (int i = 0; i < TrackBeltHull::kCount; i++) {
			px[i] = TrackBeltHull::kOutline[i][0] / kUnits;
			pz[i] = TrackBeltHull::kOutline[i][1] / kUnits;
			if (TrackBeltHull::kOutline[i][1] < floorZ) floorZ = TrackBeltHull::kOutline[i][1];
		}
		for (int i = 0; i < TrackBeltHull::kCount; i++)
			if (TrackBeltHull::kOutline[i][1] < floorZ + 0.05f) {
				if (TrackBeltHull::kOutline[i][0] > floorFront) floorFront = TrackBeltHull::kOutline[i][0];
				if (TrackBeltHull::kOutline[i][0] < floorRear) floorRear = TrackBeltHull::kOutline[i][0];
			}
	}

	void World(const Body& b, float lx, float lz, float& wx, float& wz) const
	{
		float c = std::cos(b.pitch), s = std::sin(b.pitch), rx = lx - comX, rz = lz - comZ;
		wx = b.x + rx * c - rz * s;
		wz = b.z + rx * s + rz * c;
	}

	void Local(const Body& b, float wx, float wz, float& lx, float& lz) const
	{
		float c = std::cos(b.pitch), s = std::sin(b.pitch), dx = wx - b.x, dz = wz - b.z;
		lx = dx * c + dz * s + comX;
		lz = -dx * s + dz * c + comZ;
	}

	void Impulse(Body& b, float px, float pz, float jx, float jz) const
	{
		b.vx += jx / mass;
		b.vz += jz / mass;
		b.w += ((px - b.x) * jz - (pz - b.z) * jx) / inertia;
	}

	float InverseMass(const Body& b, float px, float pz, float nx, float nz) const
	{
		float cross = (px - b.x) * nz - (pz - b.z) * nx;
		return 1.0f / mass + cross * cross / inertia;
	}
};

enum Feature {
	kNose,
	kNoseCorner,
	kBelly,
	kTailCorner,
	kTail,
	kFeatures
};

static const char* kFeatureNames[kFeatures] = {"nose", "nose floor corner", "belly", "tail floor corner", "tail"};

static int Classify(const Hull& hull, float lx, float lz)
{
	float x = lx * kUnits, z = lz * kUnits;
	if (z <= hull.floorZ + 1.5f) {
		if (x > hull.floorFront - 12.0f) return kNoseCorner;
		if (x < hull.floorRear + 12.0f) return kTailCorner;
		return kBelly;
	}
	return x > 0 ? kNose : kTail;
}

struct Contact {
	float px, pz, nx, nz, separation, lx, lz;
	float normal = 0, tangent = 0;
};

static void ClosestOnSegment(float ax, float az, float bx, float bz, float px, float pz, float& qx, float& qz)
{
	float dx = bx - ax, dz = bz - az, length = dx * dx + dz * dz;
	float t = length > 0 ? ((px - ax) * dx + (pz - az) * dz) / length : 0;
	t = Clamp(t, 0, 1);
	qx = ax + dx * t;
	qz = az + dz * t;
}

//hull corners against the ground line, and the ground's convex corners against the hull faces
static void Collide(const Hull& hull, const Body& b, const std::vector<float>& tx, const std::vector<float>& tz,
	std::vector<Contact>& out)
{
	out.clear();
	int n = TrackBeltHull::kCount;
	float wx[TrackBeltHull::kCount], wz[TrackBeltHull::kCount];
	for (int i = 0; i < n; i++) hull.World(b, hull.px[i], hull.pz[i], wx[i], wz[i]);
	for (int i = 0; i < n; i++) {
		float best = 1e9f, qx = 0, qz = 0, sx = 0, sz = 1;
		for (std::size_t s = 1; s < tx.size(); s++) {
			float cx, cz;
			ClosestOnSegment(tx[s - 1], tz[s - 1], tx[s], tz[s], wx[i], wz[i], cx, cz);
			float d = (cx - wx[i]) * (cx - wx[i]) + (cz - wz[i]) * (cz - wz[i]);
			if (d < best) {
				best = d;
				qx = cx;
				qz = cz;
				float ex = tx[s] - tx[s - 1], ez = tz[s] - tz[s - 1], l = std::sqrt(ex * ex + ez * ez);
				sx = -ez / l;
				sz = ex / l;
			}
		}
		float distance = std::sqrt(best);
		float ground = 0;
		for (std::size_t s = 1; s < tx.size(); s++)
			if (wx[i] <= tx[s] || s + 1 == tx.size()) {
				ground = tz[s - 1] + (tz[s] - tz[s - 1]) * (wx[i] - tx[s - 1]) / (tx[s] - tx[s - 1]);
				break;
			}
		bool inside = wz[i] < ground;
		float separation = inside ? -distance : distance;
		if (separation > kContactMargin) continue;
		float nx = sx, nz = sz;
		if (distance > 1e-5f) {
			nx = (wx[i] - qx) / distance * (inside ? -1.0f : 1.0f);
			nz = (wz[i] - qz) / distance * (inside ? -1.0f : 1.0f);
		}
		out.push_back({wx[i], wz[i], nx, nz, separation, hull.px[i], hull.pz[i]});
	}
	for (std::size_t v = 1; v + 1 < tx.size(); v++) {
		float before = (tz[v] - tz[v - 1]) / (tx[v] - tx[v - 1]), after = (tz[v + 1] - tz[v]) / (tx[v + 1] - tx[v]);
		if (!(before > after + 1e-4f)) continue;
		float deepest = -1e9f, fx = 0, fz = 0;
		int face = -1;
		for (int i = 0; i < n; i++) {
			int j = (i + 1) % n;
			float ex = wx[j] - wx[i], ez = wz[j] - wz[i], l = std::sqrt(ex * ex + ez * ez);
			float ox = ez / l, oz = -ex / l;
			float d = ox * (tx[v] - wx[i]) + oz * (tz[v] - wz[i]);
			if (d > deepest) {
				deepest = d;
				face = i;
				fx = ox;
				fz = oz;
			}
		}
		if (face < 0) continue;
		if (deepest < 0) {
			float px = tx[v] - fx * deepest, pz = tz[v] - fz * deepest, lx, lz;
			hull.Local(b, px, pz, lx, lz);
			out.push_back({px, pz, -fx, -fz, deepest, lx, lz});
			continue;
		}
		float best = 1e9f, qx = 0, qz = 0;
		for (int i = 0; i < n; i++) {
			int j = (i + 1) % n;
			float cx, cz;
			ClosestOnSegment(wx[i], wz[i], wx[j], wz[j], tx[v], tz[v], cx, cz);
			float d = (cx - tx[v]) * (cx - tx[v]) + (cz - tz[v]) * (cz - tz[v]);
			if (d < best) {
				best = d;
				qx = cx;
				qz = cz;
			}
		}
		float distance = std::sqrt(best);
		if (distance > kContactMargin || distance < 1e-6f) continue;
		float lx, lz;
		hull.Local(b, qx, qz, lx, lz);
		out.push_back({qx, qz, (qx - tx[v]) / distance, (qz - tz[v]) / distance, distance, lx, lz});
	}
}

static void SolveContacts(const Hull& hull, Body& b, std::vector<Contact>& contacts, float friction, float h)
{
	for (int pass = 0; pass < kIterations; pass++)
		for (Contact& c : contacts) {
			float rx = c.px - b.x, rz = c.pz - b.z;
			float vx = b.vx - b.w * rz, vz = b.vz + b.w * rx;
			float target = c.separation > 0 ? -c.separation / h
											: kBaumgarte * (std::fmax(-c.separation - kPenetrationSlop, 0.0f)) / h;
			float vn = vx * c.nx + vz * c.nz;
			float next = c.normal + (target - vn) / hull.InverseMass(b, c.px, c.pz, c.nx, c.nz);
			if (next < 0) next = 0;
			float delta = next - c.normal;
			c.normal = next;
			hull.Impulse(b, c.px, c.pz, c.nx * delta, c.nz * delta);
			float txd = c.nz, tzd = -c.nx;
			vx = b.vx - b.w * rz;
			vz = b.vz + b.w * rx;
			float limit = friction * c.normal;
			float tangent = c.tangent - (vx * txd + vz * tzd) / hull.InverseMass(b, c.px, c.pz, txd, tzd);
			tangent = Clamp(tangent, -limit, limit);
			delta = tangent - c.tangent;
			c.tangent = tangent;
			hull.Impulse(b, c.px, c.pz, txd * delta, tzd * delta);
		}
}

enum Shape {
	kBank,
	kHill,
	kRidge,
	kMesa,
	kFlat,
	kIncline,
	kFold,
	kRock
};

struct Case {
	float angle, height, crest, friction;
	int route;
	float runup;
	const char* expect;
	const char* expectBelts = "";
	int shape = kBank;
	float duration = 45.0f;
	bool drive = true;
	//m/s the drive is held to until the nose reaches the foot, 0 is full throttle from the start
	float speed = 0;
	//the park hold from the start, or once the centre passes this world x
	bool park = false;
	float parkAtX = 0;
	//units the hull starts above where it rests, so a station meets a rock from above rather than buried in it
	float lift = 0;
	float upshiftDeceleration = 0;
};

struct Result {
	const char* outcome = "stalls";
	float time = 0, pitch = 0, peakPitch = 0, springShare = 0, stopShare = 0, beltShare = 0, hullShare = 0, drainShare = 0;
	float beltPeak = 0, deepest = 1e9f, hullPeak = 0, firstTime = 0, firstX = 0, firstGap = 0;
	int beltFrames = 0;
	float progress = 0, frontGround = 0, rearGround = 0, frontU = 0, rearU = 0;
	int feature = -1;
	float featureX = 0, featureZ = 0, featureShare = 0;
	float frontDrive = 0, rearDrive = 0;
	unsigned gear = 1, crawlReturns = 0;
	//furthest progress, when it was reached, and the shares of the weight while the hull stood on the face
	float best = -1e9f, bestTime = 0;
	float faceTime = 0, faceSpring = 0, faceStop = 0, faceBelt = 0, faceHull = 0, faceFrontU = 0, faceRearU = 0;
};

struct Frame {
	float x = 0, z = 0, pitch = 0, spring = 0, stop = 0, belt = 0, hull = 0, dv = 0, drain = 0, grip = 0;
	float frontGround = 0, rearGround = 0, frontU = 0, rearU = 0;
	float progress = 0, ride = 0;
	//the root plane's height above the ground along its normal as the supports and as the stations read it, and their widest disagreement
	float supportPlane = 0, stationPlane = 0, planeSpread = 0;
	float feature[kFeatures] = {}, featureX[kFeatures] = {}, featureZ[kFeatures] = {};
	//a station carried under the park latch, last so a trajectory compares without it
	float held = 0;
};

struct Profile {
	Drivables::Config c;
	Parameters p;
	float front = 0, rear = 0, half = 0;
	TrackBeltStops::Stop stops[TrackBeltStops::kPerSide];
	unsigned stopCount = 0;
	bool belts = false;
	//each spring's ray dropped from its axle, as the in-game traces up to tester_tank_20261121 were recorded
	bool axleColumn = false;
	//the park latch grips the stations along their faces, off they are frictionless as when driven
	bool grip = true;
	const char* name = "Vehicle39";
};

static Terrain Shaped(const Case& test)
{
	if (test.shape == kHill) return Hill(test.angle, test.height, test.crest);
	if (test.shape == kRidge) return Ridge(test.angle);
	if (test.shape == kMesa) return Mesa(test.crest, test.height);
	if (test.shape == kFlat) return Flat();
	if (test.shape == kIncline) return Incline(test.angle);
	if (test.shape == kFold) return Fold(test.crest, test.angle, test.height);
	if (test.shape == kRock) return Rock(test.angle, test.height, test.crest);
	return Bank(test.angle, test.height, test.crest, test.route != kClimb);
}

static Result Replay(const Profile& profile, const Case& test, bool trace, std::vector<Frame>* history)
{
	const Drivables::Config& c = profile.c;
	const Parameters& p = profile.p;
	Hull hull;
	Terrain terrain = Shaped(test);
	std::vector<float> tx, tz;
	for (std::size_t i = 0; i < terrain.x.size(); i++) {
		tx.push_back(terrain.x[i] / kUnits);
		tz.push_back(terrain.z[i] / kUnits);
	}
	float direction = test.route == kReverseClimb ? -1.0f : 1.0f;
	float nose = -1e9f, tail = 1e9f;
	for (int i = 0; i < TrackBeltHull::kCount; i++) {
		if (TrackBeltHull::kOutline[i][0] > nose) nose = TrackBeltHull::kOutline[i][0];
		if (TrackBeltHull::kOutline[i][0] < tail) tail = TrackBeltHull::kOutline[i][0];
	}
	float startX = test.runup - tail;
	if (test.route == kClimb) startX = -test.runup - nose;
	else if (test.route == kDescend) startX = terrain.bankLow - test.runup - nose;
	if (test.shape == kRidge || test.shape == kMesa || test.shape == kIncline || test.shape == kRock)
		startX = -TrackBeltHull::kComX;
	float finish = direction > 0 ? terrain.bankHigh : terrain.bankLow;
	Body body;
	//standing on the incline's face from the start
	if (test.shape == kIncline) body.pitch = test.angle * 0.0174533f;
	{
		float wx, wz;
		hull.World(body, 0, 0, wx, wz);
		body.x = startX / kUnits - wx;
		body.z = (terrain.Height(startX) + test.lift) / kUnits - wz;
	}
	float weight = hull.mass * kGravity;
	float axleX[2] = {profile.front, -profile.rear};
	float radius[2] = {c.wheelRadF, c.wheelRadR}, rest[2] = {c.restLenF, c.restLenR};
	float travel[2] = {c.travelF, c.travelR};
	float cornerMass[2] = {
		RestingSuspension::CornerMass(hull.mass, profile.front, profile.rear, TrackBeltHull::kComX, c.hkPitchTrim, true),
		RestingSuspension::CornerMass(hull.mass, profile.front, profile.rear, TrackBeltHull::kComX, c.hkPitchTrim, false)};
	float freq = c.rideFrequencyHz > 0.05f ? c.rideFrequencyHz : 1.8f;
	float zeta = c.rideDampingRatio > 0.05f ? c.rideDampingRatio : 0.30f;
	float omega = 6.2831853f * freq;
	float capHi = c.hkSuspCapG > 0.5f ? c.hkSuspCapG : 4.0f;
	float capLo = capHi < 2.2f ? capHi : 2.2f;
	float ground[2], springLength[2], previousLength[2], lenRest[2] = {-1000.0f, -1000.0f}, duSmooth[2] = {};
	float suspN[2] = {}, u[2] = {}, support[2] = {}, terrainPitch = 0;
	bool hit[2] = {};
	for (int a = 0; a < 2; a++) {
		ground[a] = terrain.Height(startX + axleX[a]);
		springLength[a] = previousLength[a] = rest[a];
	}
	State state;
	Reset(state, p);
	float lastFx = 0, prevCommand = 0;
	bool prevValid = false, parked = false;
	std::vector<Frame> frames;
	std::vector<Contact> contacts;
	Result result;
	const float settle = 1.0f, limit = test.duration;
	int frameCount = (int)(limit / kFrame);
	for (int f = 0; f < frameCount; f++) {
		float t = f * kFrame, dt = kFrame;
		bool driving = t >= settle && test.drive;
		Frame record;
		float ox, oz;
		hull.World(body, 0, 0, ox, oz);
		ox *= kUnits;
		oz *= kUnits;
		float sp = std::sin(body.pitch), cp = std::cos(body.pitch);
		//row-major body axes as HkApplySuspension reads them, pitch only
		const float m[9] = {cp, 0, -sp, 0, 1, 0, sp, 0, cp};
		//Drivables.cpp:8892 StepPatchDynamics on the last frame's samples and spring forces, the grade zeroed under havok as at
		//8880, then 8926 PlanarMotionRuntime::Advance applying it as HkApplyDriveDeltas does at drivables/HavokPhysics.cpp:1921,
		//all ahead of the frame's sampling, springs and stops
		float throttle = driving ? 1.0f : 0.0f;
		if (driving && test.speed > 0 && (test.route != kClimb || ox + nose * cp < terrain.bankLow)
			&& body.vx * direction > test.speed)
			throttle = 0;
		//no throttle asks for the park hold, Drivables.cpp ParkingHoldRequested
		parked = parked || test.park || (test.parkAtX != 0 && ox >= test.parkAtX);
		if (parked) throttle = 0;
		if (driving || parked) {
			float seed = body.vx;
			state.forward = seed;
			state.left = 0;
			state.yawRate = 0;
			state.heading = 0;
			state.positionX = state.positionY = 0;
			FrameInput input;
			input.dt = dt;
			input.loadTargetLong = lastFx;
			input.integrate = true;
			input.drivetrain = true;
			input.positivePowerAllowed = throttle != 0;
			input.engineOn = true;
			input.throttle = throttle;
			input.parkHold = parked;
			input.brake = parked ? 1.0f : 0.0f;
			input.driveDirection = parked ? 0 : direction;
			input.gradeAcceleration = 0;
			input.normalAcceleration = kGravity * std::cos(terrainPitch);
			PatchContactSetup setup;
			setup.measuredSuspensionLoad = true;
			setup.upDot = cp;
			setup.restLenF = c.restLenF;
			setup.restLenR = c.restLenR;
			bool wheelHit[kPatchCount], grounded[kPatchCount];
			float wheelSupport[kPatchCount], load[kPatchCount], legacy[kPatchCount] = {}, mu[kPatchCount];
			float length[kPatchCount], lastLength[kPatchCount];
			for (int w = 0; w < kPatchCount; w++) {
				int a = w < 2 ? 0 : 1;
				wheelHit[w] = hit[a];
				grounded[w] = support[a] > 0.0001f;
				wheelSupport[w] = support[a];
				load[w] = suspN[a];
				mu[w] = c.gripSoft;
				length[w] = springLength[a];
				lastLength[w] = previousLength[a];
			}
			PreparePatchContacts(input, setup, {wheelHit, grounded, wheelSupport, load, legacy, mu, length, lastLength});
			StepPatchFrame(state, p, input);
			if (result.gear == 2 && state.gear == 1 && state.shiftReason == kShiftCrawl)
				result.crawlReturns++;
			result.gear = state.gear;
			lastFx = state.contactAccelerationLong;
			float command = state.forward;
			if (prevValid) record.drain = (prevCommand - seed) * direction;
			record.dv = (command - seed) * direction;
			prevCommand = command;
			prevValid = true;
			body.vx += command - seed;
			if (test.upshiftDeceleration > 0 && state.shiftTimer > 0 && state.shiftFromGear == 1 && state.pendingGear == 2)
				body.vx -= test.upshiftDeceleration * dt;
			for (int w = 0; w < kPatchCount; w++)
				(w < 2 ? result.frontDrive : result.rearDrive) += state.patch[w].forceLong * direction * dt;
		}
		//drivables/ContactSampling.cpp:139-228 tracked branch, the axle at its anchor less the rest length sets the
		//ray's heights, the ray drops through the support's running face below it
		for (int a = 0; a < 2; a++) {
			float offsets[TyrePatch::kMaxSamples], heights[TyrePatch::kMaxSamples];
			bool hits[TyrePatch::kMaxSamples];
			int samples = TyrePatch::Offsets(TyrePatch::HalfLength(radius[a], c.hkPatchFraction), (int)c.hkPatchSamples, offsets);
			float anchor = rest[a] + radius[a] - kRide;
			for (int s = 0; s < samples; s++) {
				float lx = axleX[a] + offsets[s], lz = anchor - rest[a];
				float face = profile.axleColumn ? lz : TrackBeltStops::kSupportFaceZ;
				float ax = ox + lx * cp - face * sp, axleZ = oz + lx * sp + lz * cp, origin = axleZ + rest[a];
				heights[s] = terrain.Height(ax);
				hits[s] = heights[s] >= origin - kProbeBelow && heights[s] <= origin + kProbeAbove
					&& GroundHitSelection::ClassifyVisualWheelSupport(heights[s], axleZ, false) == GroundHitSelection::kAccept;
				//the footprint read along the running face, its rise to the sample taken off
				if (!profile.axleColumn) heights[s] -= m[6] * offsets[s];
			}
			ground[a] = TyrePatch::Envelope(heights, hits, samples, ground[a], &hit[a]);
		}
		{
			float low = 1e9f, high = -1e9f, sum[2] = {};
			for (int a = 0; a < 2; a++) {
				float cx = ox + m[0] * axleX[a], nx, nz;
				terrain.Normal(cx, nx, nz);
				float height = (oz + m[6] * axleX[a] - ground[a]) * nz;
				sum[0] += height * 0.5f;
				low = std::fmin(low, height);
				high = std::fmax(high, height);
			}
			for (unsigned i = 0; i < profile.stopCount; i++) {
				const TrackBeltStops::Stop& stop = profile.stops[i];
				float faceX = ox + m[0] * stop.x + m[2] * stop.z, faceZ = oz + m[6] * stop.x + m[8] * stop.z, nx, nz;
				terrain.Normal(faceX, nx, nz);
				float height = (faceZ - terrain.Height(faceX)) * nz - stop.z;
				sum[1] += height / profile.stopCount;
				low = std::fmin(low, height);
				high = std::fmax(high, height);
			}
			record.supportPlane = sum[0];
			record.stationPlane = sum[1];
			record.planeSpread = high - low;
		}
		//drivables/ContactSampling.cpp:55 UpdatePlane, pitch only
		float wheelbase = profile.front + profile.rear;
		float planePitch = std::atan((ground[0] - ground[1]) / wheelbase);
		float contactPitch = Clamp(planePitch, -0.8f, 0.8f);
		terrainPitch = Clamp(planePitch, -0.45f, 0.45f);
		//drivables/SuspensionSprings.cpp:112-211 support and spring length, no contact authority
		for (int a = 0; a < 2; a++) {
			float anchor = rest[a] + radius[a] - kRide, maxLen = rest[a] + travel[a], minLen = rest[a] - travel[a];
			float rayLen = maxLen + radius[a];
			float dist = hit[a] ? PlaneNormalDistance(oz, anchor, ground[a], axleX[a], 0, contactPitch, 0) : 1000.0f;
			previousLength[a] = springLength[a];
			springLength[a] = hit[a] && dist <= rayLen ? Clamp(dist - radius[a], minLen, maxLen) : maxLen;
			support[a] = hit[a] ? ContactSupport(dist, rayLen + kContactFullOvertravel, rayLen + kContactReleaseOvertravel) : 0;
		}
		//drivables/HavokPhysics.cpp:2136 HkApplySuspension, the corner loop from 2285 without contact authority and the impulse at 2538
		float capG = Remap(std::fabs(body.vx) * kUnits, 150.0f, 1000.0f, capLo, capHi);
		float totalZ = 0, torque = 0;
		for (int a = 0; a < 2; a++) {
			if (support[a] <= 0.0001f) {
				suspN[a] = 0;
				duSmooth[a] = 0;
				lenRest[a] = -1000.0f;
				continue;
			}
			float cornerZ = oz + m[6] * axleX[a];
			u[a] = (ground[a] - cornerZ) / kUnits;
			float travelM = travel[a] / kUnits;
			if (travelM < 0.05f) travelM = 0.05f;
			if (u[a] > travelM) u[a] = travelM;
			else if (u[a] < -travelM * 2.0f) u[a] = -travelM * 2.0f;
			float prev = lenRest[a];
			float rate = prev > -900.0f && dt > 0.001f ? (u[a] - prev) / dt : 0;
			rate = Clamp(rate, -3.0f, 3.0f);
			lenRest[a] = u[a];
			duSmooth[a] += (rate - duSmooth[a]) * (dt / (dt + 0.04f));
			HavokBody::SuspensionCornerForceInput springInput;
			springInput.compressionM = u[a];
			springInput.compressionRate = duSmooth[a];
			springInput.cornerMass = cornerMass[a];
			springInput.angularFrequency = omega;
			springInput.dampingRatio = zeta;
			springInput.support = support[a];
			HavokBody::SuspensionCornerForceResult spring = HavokBody::SolveSuspensionCornerForce(springInput);
			suspN[a] = spring.valid ? spring.force : 0;
			//newton seconds for the left and right corner, havok momentum and its impulse scale cancel in real units
			float imp = HavokBody::SuspensionImpulse(suspN[a], dt, cornerMass[a], capG)
				/ (HavokBody::kMetresToGame * HavokBody::kVelScale) * 2.0f;
			//undoes LeverWorld's divide by 7 to metres, its lever is planar and leaves out the centre of mass height
			float lever, leverY;
			HavokBody::LeverWorld(m, axleX[a] - TrackBeltHull::kComX, 0, &lever, &leverY);
			lever *= 7.0f / kUnits;
			totalZ += imp;
			torque += lever * imp;
		}
		body.vz += totalZ / hull.mass;
		body.w += torque / hull.inertia;
		record.spring = totalZ;
		//drivables/TravelStop.cpp:71 Apply in the pitch plane, each axle pair is one stop and each belt station one
		//stop for both belts, solved together
		{
			float px[4], py[4], pz[4], gap[2] = {}, point[2] = {};
			bool live[2] = {};
			int count = 0;
			for (int a = 0; a < 2; a++) {
				if (!hit[a]) continue;
				float stopTravel = TravelStopCore::StopTravel(travel[a]);
				gap[a] = stopTravel - (ground[a] - (oz + m[6] * axleX[a]));
				if (!TravelStopCore::Climbable(gap[a], radius[a])) continue;
				point[a] = ox + cp * axleX[a];
				for (int side = 0; side < 2; side++) {
					px[a * 2 + side] = point[a];
					py[a * 2 + side] = side ? -profile.half : profile.half;
					pz[a * 2 + side] = ground[a];
				}
				live[a] = true;
				count += 2;
			}
			//drivables/TrackBeltSupport.cpp Sample, a vertical ray at each station's running face below its ceiling
			constexpr unsigned kStops = TrackBeltStops::kPerSide;
			float beltX[kStops] = {}, beltZ[kStops] = {}, beltGap[kStops] = {}, beltNormal[kStops][3] = {};
			bool beltLive[kStops] = {};
			int beltCount = 0;
			for (unsigned i = 0; profile.belts && i < profile.stopCount; i++) {
				const TrackBeltStops::Stop& stop = profile.stops[i];
				float faceX = ox + m[0] * stop.x + m[2] * stop.z, faceZ = oz + m[6] * stop.x + m[8] * stop.z;
				float ceiling = TrackBeltStops::Ceiling(stop, faceZ), height = terrain.Height(faceX), nx, nz;
				if (height < ceiling - kProbeBelow || height > ceiling + kProbeAbove
					|| GroundHitSelection::ClassifyVisualWheelSupport(height, ceiling, false) != GroundHitSelection::kAccept)
					continue;
				terrain.Normal(faceX, nx, nz);
				if (!TrackBeltStops::FaceNormal(nx, 0, nz, beltNormal[i])) continue;
				//drivables/TravelStop.cpp:104 the gap at the current pose
				beltGap[i] = TrackBeltStops::Gap(stop, faceZ, height);
				if (!TrackBeltStops::Engages(stop, beltGap[i])) continue;
				beltX[i] = faceX;
				beltZ[i] = height;
				beltLive[i] = true;
				beltCount++;
			}
			if (count || beltCount) {
				TravelStopCore::Plane plane;
				if (count == 4) plane = TravelStopCore::FitPlane(px, py, pz);
				float normal[3];
				float length = TravelStopCore::Normal(plane, normal);
				float allowed[2] = {}, inverse[2] = {}, accumulated[2] = {};
				for (int a = 0; a < 2; a++) {
					if (!live[a]) continue;
					allowed[a] = TravelStopCore::AllowedApproach(gap[a] / length / kUnits, dt);
					inverse[a] = hull.InverseMass(body, point[a] / kUnits, ground[a] / kUnits, normal[0], normal[2]);
				}
				float beltAllowed[kStops] = {}, beltInverse[kStops] = {}, beltImpulse[kStops] = {};
				//drivables/TravelStop.cpp:133 the park latch grips each station along the face with its side's driven patch grip,
				//both belts in one row so the grip is the two patches' mean, the hull's nose projected on the face its tangent,
				//and a held station's rows act on the velocity with the step's gravity the substep below adds
				bool held = profile.grip && beltCount && state.parkingBrake;
				float beltTangent[kStops][2] = {}, beltGrip[kStops] = {}, tangentInverse[kStops][2] = {}, beltFriction[kStops][2] = {};
				float fall = held ? -kGravity * dt : 0;
				for (unsigned i = 0; i < kStops; i++) {
					if (!beltLive[i]) continue;
					beltAllowed[i] = TrackBeltStops::Allowed(beltGap[i] / kUnits, beltNormal[i], dt, TrackBeltStops::kRecovery / kUnits);
					beltInverse[i] = hull.InverseMass(body, beltX[i] / kUnits, beltZ[i] / kUnits, beltNormal[i][0], beltNormal[i][2]);
					if (!held) continue;
					const float* n = beltNormal[i];
					float into = cp * n[0] + sp * n[2], ax = cp - into * n[0], az = sp - into * n[2];
					float length = std::sqrt(ax * ax + az * az);
					if (!(length > 1.0e-3f)) continue;
					beltTangent[i][0] = ax / length;
					beltTangent[i][1] = az / length;
					tangentInverse[i][0] = hull.InverseMass(body, beltX[i] / kUnits, beltZ[i] / kUnits, beltTangent[i][0], beltTangent[i][1]);
					tangentInverse[i][1] = 1.0f;
					beltGrip[i] = (state.patch[2].mu + state.patch[3].mu) * 0.5f;
				}
				bool carrying = false;
				for (int pass = 0; pass < TrackBeltStops::kHeldPasses; pass++) {
					if (pass == TravelStopCore::kPasses && !carrying) break;
					for (int a = 0; a < 2; a++) {
						if (!live[a]) continue;
						float qx = point[a] / kUnits, qz = ground[a] / kUnits;
						float vx = body.vx - body.w * (qz - body.z), vz = body.vz + body.w * (qx - body.x);
						float approach = -(vx * normal[0] + vz * normal[2]);
						float delta = TravelStopCore::Step(approach, allowed[a], inverse[a], accumulated[a]);
						if (delta != 0) hull.Impulse(body, qx, qz, normal[0] * delta, normal[2] * delta);
					}
					for (unsigned i = 0; i < kStops; i++) {
						if (!beltLive[i]) continue;
						const float* n = beltNormal[i];
						float qx = beltX[i] / kUnits, qz = beltZ[i] / kUnits;
						float vx = body.vx - body.w * (qz - body.z), vz = body.vz + body.w * (qx - body.x);
						if (held) vz += fall;
						float approach = -(vx * n[0] + vz * n[2]);
						float delta = TravelStopCore::Step(approach, beltAllowed[i], beltInverse[i], beltImpulse[i]);
						if (delta != 0) hull.Impulse(body, qx, qz, n[0] * delta, n[2] * delta);
						carrying |= held && beltImpulse[i] > 0;
						if (!(beltGrip[i] > 0)) continue;
						const float* t = beltTangent[i];
						vx = body.vx - body.w * (qz - body.z);
						vz = body.vz + body.w * (qx - body.x) + fall;
						float slip[2] = {vx * t[0] + vz * t[1], 0}, change[2];
						TrackBeltStops::Grip(slip, tangentInverse[i], beltGrip[i] * beltImpulse[i], beltFriction[i], change);
						if (change[0] != 0) hull.Impulse(body, qx, qz, t[0] * change[0], t[1] * change[0]);
					}
				}
				record.held = carrying ? 1.0f : 0;
				for (unsigned i = 0; i < kStops; i++) {
					record.grip += std::fabs(beltFriction[i][0]);
					if (!(beltGrip[i] > 0) || beltFriction[i][0] == 0) continue;
					//the solved grip only opposes the slip the step integrates and stays within grip times the stop impulse
					float qx = beltX[i] / kUnits, qz = beltZ[i] / kUnits;
					float slip = (body.vx - body.w * (qz - body.z)) * beltTangent[i][0]
						+ (body.vz + body.w * (qx - body.x) + fall) * beltTangent[i][1];
					s_gripRows++;
					s_gripAlong = std::fmax(s_gripAlong, beltFriction[i][0] > 0 ? slip : -slip);
					if (beltFriction[i][0] * slip > kGripSlip * std::fabs(beltFriction[i][0])
						|| std::fabs(beltFriction[i][0]) > beltGrip[i] * beltImpulse[i] * 1.0001f)
						s_gripWrong++;
				}
				record.stop = (accumulated[0] + accumulated[1]) * normal[2];
				bool engaged = false;
				for (unsigned i = 0; i < kStops; i++) {
					if (!(beltImpulse[i] > 0)) continue;
					record.belt += beltImpulse[i] * beltNormal[i][2];
					if (beltGap[i] < result.deepest) result.deepest = beltGap[i];
					if (!result.beltFrames && !engaged) {
						result.firstTime = t;
						result.firstX = profile.stops[i].x;
						result.firstGap = beltGap[i];
					}
					engaged = true;
				}
				if (engaged) result.beltFrames++;
			}
		}
		float h = dt / kSubsteps;
		for (int s = 0; s < kSubsteps; s++) {
			body.vz -= kGravity * h;
			Collide(hull, body, tx, tz, contacts);
			SolveContacts(hull, body, contacts, test.friction, h);
			for (const Contact& contact : contacts) {
				float vertical = contact.normal * contact.nz - contact.tangent * contact.nx;
				record.hull += vertical;
				int feature = Classify(hull, contact.lx, contact.lz);
				record.feature[feature] += contact.normal;
				record.featureX[feature] += contact.normal * contact.lx * kUnits;
				record.featureZ[feature] += contact.normal * contact.lz * kUnits;
			}
			body.x += body.vx * h;
			body.z += body.vz * h;
			body.pitch += body.w * h;
		}
		hull.World(body, 0, 0, ox, oz);
		record.x = ox * kUnits;
		record.z = oz * kUnits;
		record.pitch = body.pitch * 57.2958f;
		record.frontGround = ground[0];
		record.rearGround = ground[1];
		record.frontU = u[0] * kUnits;
		record.rearU = u[1] * kUnits;
		record.progress = (record.x - startX) * direction;
		{
			float nx, nz;
			terrain.Normal(record.x, nx, nz);
			record.ride = (record.z - terrain.Height(record.x)) * nz;
		}
		if (driving && test.shape != kIncline && std::fabs(record.pitch - test.angle * direction) < 3.0f) {
			result.faceTime += dt;
			result.faceSpring += record.spring / weight;
			result.faceStop += record.stop / weight;
			result.faceBelt += record.belt / weight;
			result.faceHull += record.hull / weight;
			result.faceFrontU += record.frontU * dt;
			result.faceRearU += record.rearU * dt;
		}
		frames.push_back(record);
		if (history) history->push_back(record);
		if (std::fabs(record.pitch) > result.peakPitch) result.peakPitch = std::fabs(record.pitch);
		if (driving || !test.drive) {
			if (record.belt / (weight * dt) > result.beltPeak) result.beltPeak = record.belt / (weight * dt);
			if (record.hull / (weight * dt) > result.hullPeak) result.hullPeak = record.hull / (weight * dt);
		}
		if (trace && f % 30 == 0)
			std::printf("    t %5.2f x %7.1f z %6.1f pitch %5.1f gnd %6.1f/%6.1f u %5.1f/%5.1f spring %.2f stop %.2f belt %.2f hull %.2f dv %.2f drain %.2f gear %u\n",
				t, record.x, record.z, record.pitch, ground[0], ground[1], record.frontU, record.rearU,
				record.spring / (weight * dt), record.stop / (weight * dt), record.belt / (weight * dt),
				record.hull / (weight * dt), record.dv, record.drain, state.gear);
		result.time = t;
		if (record.progress > result.best) {
			result.best = record.progress;
			result.bestTime = t;
		} else if (driving && test.speed > 0 && record.progress < result.best - 150.0f) {
			result.outcome = "slides back";
			break;
		}
		float rearMost = direction > 0 ? ox * kUnits - profile.rear * cp : ox * kUnits + profile.front * cp;
		if ((rearMost - finish) * direction > 100.0f) {
			result.outcome = "crosses";
			break;
		}
		if (std::fabs(record.pitch) > 70.0f) {
			result.outcome = "flips";
			break;
		}
		int window = (int)(3.0f / kFrame);
		if (driving && !test.parkAtX && t > settle + 6.0f && (int)frames.size() > window
			&& std::fabs(record.x - frames[frames.size() - 1 - window].x) < 3.0f)
			break;
		if (f + 1 == frameCount && std::fabs(record.x - frames[frames.size() - 1 - (int)(10.0f / kFrame)].x) > 3.0f)
			result.outcome = "creeps";
	}
	int span = (int)(2.0f / kFrame);
	if (span > (int)frames.size()) span = (int)frames.size();
	Frame sum;
	for (int i = (int)frames.size() - span; i < (int)frames.size(); i++) {
		const Frame& r = frames[i];
		sum.pitch += r.pitch / span;
		sum.spring += r.spring;
		sum.stop += r.stop;
		sum.belt += r.belt;
		sum.hull += r.hull;
		sum.dv += r.dv;
		sum.drain += r.drain;
		sum.frontGround += r.frontGround / span;
		sum.rearGround += r.rearGround / span;
		sum.frontU += r.frontU / span;
		sum.rearU += r.rearU / span;
		for (int k = 0; k < kFeatures; k++) {
			sum.feature[k] += r.feature[k];
			sum.featureX[k] += r.featureX[k];
			sum.featureZ[k] += r.featureZ[k];
		}
	}
	float impulse = weight * span * kFrame;
	result.pitch = sum.pitch;
	result.springShare = sum.spring / impulse;
	result.stopShare = sum.stop / impulse;
	result.beltShare = sum.belt / impulse;
	result.hullShare = sum.hull / impulse;
	result.drainShare = sum.dv > 1e-4f ? sum.drain / sum.dv : 0;
	result.progress = (frames.back().x - startX) * direction;
	if (result.faceTime > 0) {
		result.faceSpring /= result.faceTime;
		result.faceStop /= result.faceTime;
		result.faceBelt /= result.faceTime;
		result.faceHull /= result.faceTime;
		result.faceFrontU /= result.faceTime;
		result.faceRearU /= result.faceTime;
	}
	result.frontGround = sum.frontGround;
	result.rearGround = sum.rearGround;
	result.frontU = sum.frontU;
	result.rearU = sum.rearU;
	float total = 0;
	for (int k = 0; k < kFeatures; k++) total += sum.feature[k];
	for (int k = 0; k < kFeatures; k++)
		if (sum.feature[k] > 0 && (result.feature < 0 || sum.feature[k] > sum.feature[result.feature])) result.feature = k;
	if (result.feature >= 0) {
		result.featureX = sum.featureX[result.feature] / sum.feature[result.feature];
		result.featureZ = sum.featureZ[result.feature] / sum.feature[result.feature];
		result.featureShare = sum.feature[result.feature] / total;
	}
	return result;
}

//every run against the same run on frictionless stations, as at HEAD 0033eb298: a run in which no station carries
//under the park latch is bit-identical, and a parked one in which one does parts from it no sooner than that frame
static int s_gripRuns = 0, s_gripSame = 0, s_gripParted = 0;

static Result Run(const Profile& profile, const Case& test, bool trace, std::vector<Frame>* history = nullptr)
{
	std::vector<Frame> held, bare;
	Result result = Replay(profile, test, trace, &held);
	if (history) history->insert(history->end(), held.begin(), held.end());
	if (!profile.grip) return result;
	Profile slick = profile;
	slick.grip = false;
	Replay(slick, test, false, &bare);
	std::size_t first = 0, latch = 0;
	while (first < held.size() && first < bare.size() && !std::memcmp(&held[first], &bare[first], offsetof(Frame, held))) first++;
	while (latch < held.size() && !(held[latch].held > 0)) latch++;
	bool parked = test.park || test.parkAtX != 0;
	s_gripRuns++;
	if (first == held.size() && held.size() == bare.size()) s_gripSame++;
	else if (first >= latch && parked) s_gripParted++;
	else {
		failures++;
		std::printf("FAIL: %s %.0f degree shape %d %s parts from frictionless stations on frame %zu, a station first carries under the latch on frame %zu\n",
			profile.name, test.angle, test.shape, parked ? "parked" : "driven", first, latch);
	}
	return result;
}

static void Print(const Case& test, const Result& r)
{
	std::printf("  %4.1f %5.0f %5.0f %4.2f %-10s %-5s %-7s %5.1f %5.1f/%5.1f %6.0f %5.2f %5.2f %5.2f %5.2f %5.2f  %-17s %4.2f %+6.1f %5.1f\n",
		test.angle, test.height, test.crest, test.friction, RouteName(test.route), r.beltFrames || r.beltShare ? "belt" : "-",
		r.outcome, r.time, r.pitch, r.peakPitch, r.progress, r.springShare, r.stopShare, r.beltShare, r.hullShare,
		r.drainShare, r.feature >= 0 ? kFeatureNames[r.feature] : "none", r.featureShare, r.featureX, r.featureZ);
}

static void Header()
{
	std::printf("  bank  high crest   mu route      stops outcome    t  pitch/peak progress  sprg  stop  belt  hull drain  carried by        share      x     z\n");
}

//the in-game stall, tester_tank_20261121 user_hill_stuck.log: 22.5-23.1 degrees, springs 0.41-0.54, drive drained
constexpr float kSignaturePitchLow = 20.0f, kSignaturePitchHigh = 24.0f;
constexpr float kSignatureSpringLow = 0.40f, kSignatureSpringHigh = 0.55f;
constexpr float kSignatureDrain = 0.9f;

static bool Signature(const Result& r)
{
	return !std::strcmp(r.outcome, "stalls") && r.pitch >= kSignaturePitchLow && r.pitch <= kSignaturePitchHigh
		&& r.springShare >= kSignatureSpringLow && r.springShare <= kSignatureSpringHigh
		&& r.drainShare > kSignatureDrain;
}

static std::string Verdict(const Result& r)
{
	if (std::strcmp(r.outcome, "stalls")) return r.outcome;
	if (r.feature == kNose || r.feature == kNoseCorner) return "stalls:nose";
	if (r.feature == kTail || r.feature == kTailCorner) return "stalls:tail";
	return r.feature == kBelly ? "stalls:belly" : "stalls:none";
}

//without the belt stops the hull's 0.15 slides over the crest, a grippier contact high-centres the belly
//on it, a bank steeper than the hull's end bevel stops the nose or tail at its toe. with them the belt
//carries the belly over the crest at any grip, the hull's nose and tail still meet a bank steeper than
//their bevels before the end runs do
static const Case kBaseline[] = {
	{35, 100, 0, 0.15f, kClimb, 10, "crosses", "crosses"},
	{35, 100, 0, 0.30f, kClimb, 10, "crosses", "crosses"},
	{35, 100, 0, 0.70f, kClimb, 10, "stalls:belly", "crosses"},
	{35, 100, 0, 1.00f, kClimb, 10, "stalls:belly", "crosses"},
	{35, 105, 0, 1.00f, kClimb, 10, "stalls:belly", "crosses"},
	{35, 100, 0, 1.00f, kClimb, 300, "stalls:belly", "crosses"},
	{35, 100, 60, 1.00f, kClimb, 10, "stalls:belly", "crosses"},
	{35, 150, 0, 0.15f, kClimb, 10, "crosses", "crosses"},
	{35, 150, 0, 1.00f, kClimb, 10, "stalls:belly", "crosses"},
	{25, 100, 0, 1.00f, kClimb, 10, "crosses", "crosses"},
	{45, 100, 0, 0.70f, kClimb, 10, "stalls:nose", "stalls:nose"},
	{35, 100, 0, 0.15f, kDescend, 10, "crosses", "crosses"},
	{35, 100, 0, 1.00f, kDescend, 10, "crosses", "crosses"},
	{35, 100, 0, 0.15f, kReverseClimb, 10, "crosses", "crosses"},
	{35, 100, 0, 0.70f, kReverseClimb, 10, "stalls:tail", "stalls:tail"},
	{30, 100, 0, 0.70f, kReverseClimb, 10, "stalls:belly", "crosses"},
	{30, 100, 0, 1.00f, kReverseClimb, 10, "stalls:tail", "crosses"},
	{35, 100, 0, 1.00f, kReverseClimb, 10, "stalls:tail", "stalls:tail"},
	{45, 100, 0, 1.00f, kClimb, 10, "stalls:nose", "stalls:nose"},
};

//the support column's outcome on each baseline bank with the belt stops
static const char* kBaselineNow[] = {"crosses", "crosses", "crosses", "crosses", "crosses", "crosses", "crosses", "crosses",
	"crosses", "crosses", "stalls:nose", "crosses", "crosses", "crosses", "stalls:tail", "crosses", "crosses", "stalls:tail",
	"stalls:nose"};

//no station reaches its stop: flat ground and smooth hills whose crest and toe are rounded wider than the span sags
static const Case kSmooth[] = {
	{0, 0, 0, 1.00f, kClimb, 10, "", "", kFlat, 12},
	{10, 400, 3000, 1.00f, kClimb, 800, "", "", kHill},
	{20, 400, 3000, 1.00f, kClimb, 800, "", "", kHill},
};

//drivables/TrackLowerRun.cpp:25 SupportGround and LowerRun from the drawn links, drivables/TrackBeltSupport.cpp Bind
static bool BuildStops(Profile& profile)
{
	const Drivables::Config& c = profile.c;
	float ground = 0;
	for (int w = 0; w < 4; w++) ground += (TrackBeltLinks::kSupportZ[w] - (w < 2 ? c.wheelRadF : c.wheelRadR)) * 0.25f;
	TrackBelt::Vector links[TrackBeltLinks::kCount];
	for (unsigned i = 0; i < TrackBeltLinks::kCount; i++)
		links[i] = {TrackBeltLinks::kLinks[i][0], TrackBeltLinks::kLinks[i][1], TrackBeltLinks::kLinks[i][2] - ground};
	TrackBelt::Station stations[TrackBelt::kStations];
	unsigned count = TrackBelt::Run(links, TrackBeltLinks::kCount, -profile.rear, profile.front, c.trackBeltThickness, stations);
	profile.stopCount = TrackBeltStops::Build(stations, count, ground, c.travelF, c.travelR, c.wheelRadF, c.wheelRadR, profile.stops);
	TrackBeltStops::Fit fit = TrackBeltStops::Check(profile.stops, profile.stopCount);
	std::printf("belt stops: thickness %.2f, rest plane %.3f,", c.trackBeltThickness, ground);
	for (unsigned i = 0; i < profile.stopCount; i++)
		std::printf(" %.1f/%.2f%s", profile.stops[i].x, profile.stops[i].z, profile.stops[i].sprung ? "s" : "e");
	std::printf(", %s\n", fit == TrackBeltStops::kFits ? "fits" : "does not fit");
	return profile.stopCount == TrackBeltStops::kPerSide && fit == TrackBeltStops::kFits;
}

static float Drift(const std::vector<Frame>& frames, float from, float Frame::* field)
{
	float low = 1e9f, high = -1e9f;
	for (std::size_t i = (std::size_t)(from / kFrame); i < frames.size(); i++) {
		low = std::fmin(low, frames[i].*field);
		high = std::fmax(high, frames[i].*field);
	}
	return high - low;
}

//game units the supports and the stations may disagree on a uniform face's plane, the profile tables' rounding
constexpr float kPlaneSpread = 0.05f;
//level ground against the axle column, ten times the float noise the footprint's rise leaves
constexpr float kLevelLength = 1e-4f, kLevelPitch = 1e-5f, kLevelShare = 1e-5f;

static bool Same(const std::vector<Frame>& a, const std::vector<Frame>& b)
{
	if (a.size() != b.size()) return false;
	for (std::size_t i = 0; i < a.size(); i++)
		if (std::memcmp(&a[i], &b[i], sizeof(Frame))) return false;
	return true;
}

static int Rank(const Result& r)
{
	if (!std::strcmp(r.outcome, "crosses")) return 2;
	return std::strcmp(r.outcome, "stalls") ? 0 : 1;
}

static void FaceHeader()
{
	std::printf("  column lead  face  m/s  outcome      reach      t | on the face: s  sprg  stop  belt  hull  u front/rear\n");
}

static void FaceRow(const char* column, const Case& test, const Result& r)
{
	std::printf("  %-6s %4.0f %5.1f %4.1f  %-11s %6.0f %6.1f | %13.1f %5.2f %5.2f %5.2f %5.2f %6.1f/%5.1f\n", column, test.crest,
		test.angle, test.speed, r.outcome, r.best, r.bestTime, r.faceTime, r.faceSpring, r.faceStop, r.faceBelt, r.faceHull,
		r.faceFrontU, r.faceRearU);
}

//the m26's banks: the axle column's outcomes without and with the belt stops, then the support column's with them
static void Baseline(const Profile& profile)
{
	Profile axle = profile, off = profile;
	axle.axleColumn = off.axleColumn = true;
	off.belts = false;
	if (!profile.belts) {
		failures++;
		std::printf("FAIL: the pershing's belt does not fit its stops\n");
		return;
	}
	Header();
	int matches = 0, cleared = 0, changed = 0;
	float frontDrive = 0, rearDrive = 0;
	for (std::size_t i = 0; i < sizeof(kBaseline) / sizeof(*kBaseline); i++) {
		const Case& test = kBaseline[i];
		Result before = Run(off, test, false), belted = Run(axle, test, false), now = Run(profile, test, false);
		Print(test, before);
		Print(test, belted);
		Print(test, now);
		frontDrive += before.frontDrive;
		rearDrive += before.rearDrive;
		std::string verdict = Verdict(before), fixed = Verdict(belted), current = Verdict(now);
		std::printf("    axle column without the belt stops %s, with them %s, support column %s%s\n", verdict.c_str(), fixed.c_str(),
			current.c_str(), fixed == current ? "" : "  CHANGED");
		changed += fixed != current;
		if (verdict != test.expect) {
			failures++;
			std::printf("FAIL: the axle column without the belt stops expected %s, got %s\n", test.expect, verdict.c_str());
		}
		if (fixed != test.expectBelts) {
			failures++;
			std::printf("FAIL: the axle column with the belt stops expected %s, got %s\n", test.expectBelts, fixed.c_str());
		}
		if (current != kBaselineNow[i]) {
			failures++;
			std::printf("FAIL: the support column expected %s, got %s\n", kBaselineNow[i], current.c_str());
		}
		if (Signature(before)) {
			matches++;
			cleared += !Signature(belted) && !Signature(now);
			std::printf("    in-game signature: %.1f degrees, springs %.2f, drive drained %.2f\n", before.pitch, before.springShare,
				before.drainShare);
		}
		if (Signature(belted) || Signature(now)) {
			failures++;
			std::printf("FAIL: the belt stops keep the in-game stall\n");
		}
	}
	std::printf("baseline outcomes the support column changes: %d of %d\n", changed, (int)(sizeof(kBaseline) / sizeof(*kBaseline)));
	{
		//high-centred on a crest 30 high with a flat top 200 wide, the springs hang past their reach
		Case rest{0, 30, 200, 1.00f, kClimb, 0, "", "", kMesa, 11.0f, false};
		Profile bare = profile;
		bare.belts = false;
		std::vector<Frame> a, b;
		Result before = Run(bare, rest, false, &a), after = Run(profile, rest, false, &b);
		float drift = Drift(b, 6.0f, &Frame::z), pitch = Drift(b, 6.0f, &Frame::pitch);
		std::printf("resting ten seconds high-centred on a crest: without the stops hull %.2f, springs %.2f, z %.2f; with them belt %.2f peak %.2f, hull %.2f peak %.2f, springs %.2f, deepest gap %.2f, z %.2f, pitch %.2f, over the last five seconds z moves %.3f, pitch %.3f\n",
			before.hullShare, before.springShare, a.back().z, after.beltShare, after.beltPeak, after.hullShare, after.hullPeak,
			after.springShare, after.deepest, b.back().z, b.back().pitch, drift, pitch);
		if (!(after.beltShare > 0.95f && after.beltShare < 1.05f) || after.hullPeak > 0.01f || after.deepest < -1.0f
			|| drift > 0.5f || pitch > 0.1f) {
			failures++;
			std::printf("FAIL: a hull resting on its belt stops does not hold still on them\n");
		}
		//frictionless stops on a sharp ridge with no drive or brake, the hull slides off to whichever side it tips
		Case ridge{10, 0, 0, 1.00f, kClimb, 0, "", "", kRidge, 11.0f, false};
		std::vector<Frame> c;
		Result slid = Run(profile, ridge, false, &c);
		std::printf("resting on a sharp 10 degree ridge with no drive: belt %.2f, hull %.2f, springs %.2f, x moves %.1f\n",
			slid.beltShare, slid.hullShare, slid.springShare, c.back().x - c.front().x);
	}
	std::printf("friction sweep, the 35 degree bank 100 high, the axle column then the support column, both on the belt stops:\n");
	for (float mu : {0.15f, 0.3f, 0.5f, 0.7f, 1.0f, 1.2f}) {
		Case test{35, 100, 0, mu, kClimb, 10, ""};
		Print(test, Run(axle, test, false));
		Print(test, Run(profile, test, false));
	}
	bool frontDriven = frontDrive > rearDrive * 0.02f;
	std::printf("front patches driven: %s (front %.0f N s, rear %.0f N s along the drive)\n", frontDriven ? "yes" : "no",
		frontDrive, rearDrive);
	if (!frontDriven || rearDrive <= 0) {
		failures++;
		std::printf("FAIL: the Pershing must drive both ends of the tracks\n");
	}
	if (!matches) {
		failures++;
		std::printf("FAIL: no baseline case reproduces the in-game stall\n");
	}
	std::printf("%d baseline cases reproduce the in-game stall with the axle column and no belt stops, %d clear it with them\n",
		matches, cleared);
}

static void Suite(const Profile& profile)
{
	Profile axle = profile;
	axle.axleColumn = true;
	bool tank = !std::strcmp(profile.name, "Vehicle39") || !std::strcmp(profile.name, "Vehicle41");
	if (tank || !std::strcmp(profile.name, "Vehicle42")) {
		float angle = !std::strcmp(profile.name, "Vehicle41") ? 5.0f : 10.0f;
		Case launch{angle, 0, 0, 1.0f, kClimb, 0, "", "", kIncline, 12.0f};
		//havok drains speed outside the gearbox, here 0.5 m/s over the 0.2 s shift
		launch.upshiftDeceleration = 2.5f;
		Result climb = Run(profile, launch, false);
		std::printf("standing start at %.0f degrees: gear %u, %u crawl returns\n", angle, climb.gear, climb.crawlReturns);
		if (climb.gear < 3 || climb.crawlReturns > 1) {
			failures++;
			std::printf("FAIL: %s must reach third without repeatedly falling back to first\n", profile.name);
		}
	}
	std::printf("level ground, the support column against the axle column:\n");
	{
		Case drive{0, 0, 0, 1.00f, kClimb, 10, "", "", kFlat, 12};
		Case park = drive;
		park.drive = false;
		park.park = true;
		for (const Case* test : {&drive, &park}) {
			std::vector<Frame> a, b;
			Result before = Run(axle, *test, false, &a), after = Run(profile, *test, false, &b);
			if (test->drive && !(after.frontDrive > 0 && after.rearDrive > 0)) {
				failures++;
				std::printf("FAIL: expected drive at both ends, front %.0f rear %.0f N s\n", after.frontDrive, after.rearDrive);
			}
			float length = 0, height = 0, pitch = 0, spring = 0, peak = 0;
			for (std::size_t i = 0; i < a.size() && i < b.size(); i++) {
				length = std::fmax(length, std::fmax(std::fabs(a[i].x - b[i].x), std::fmax(std::fabs(a[i].frontU - b[i].frontU), std::fabs(a[i].rearU - b[i].rearU))));
				height = std::fmax(height, std::fabs(a[i].z - b[i].z));
				pitch = std::fmax(pitch, std::fabs(a[i].pitch - b[i].pitch));
				spring = std::fmax(spring, std::fabs(a[i].spring - b[i].spring) / (TrackBeltHull::kMass * kGravity * kFrame));
				peak = std::fmax(peak, std::fabs(b[i].pitch));
			}
			std::printf("    flat %s: %zu frames, %s, hull pitch within %.1e deg, largest difference x/u %.1e z %.1e units, pitch %.1e deg, springs %.1e of the weight\n",
				test->park ? "parked" : "driven", b.size(), after.outcome, peak, length, height, pitch, spring);
			if (a.size() != b.size() || std::strcmp(before.outcome, after.outcome) || length > kLevelLength || height > kLevelLength
				|| pitch > kLevelPitch || spring > kLevelShare) {
				failures++;
				std::printf("FAIL: the support column moves a hull on level ground\n");
			}
		}
	}
	if (profile.belts) {
		std::printf("smooth ground, no station reaches its stop and the belt stops leave the trajectory alone:\n");
		Profile bare = profile;
		bare.belts = false;
		for (const Case& test : kSmooth) {
			std::vector<Frame> a, b;
			Result before = Run(bare, test, false, &a), after = Run(profile, test, false, &b);
			Print(test, after);
			bool same = Same(a, b);
			std::printf("    %zu frames, stations engaged on %d frames, %s\n", b.size(), after.beltFrames, same ? "identical" : "DIFFERENT");
			if (after.beltFrames || !same) {
				failures++;
				std::printf("FAIL: the belt stops changed a trajectory where none should engage\n");
			}
		}
	}
	std::printf("moderate hills, toe and crest rounded to 3000, the axle column then the support column:\n");
	Header();
	for (float angle : {10.0f, 20.0f}) {
		Case test{angle, 400, 3000, 1.00f, kClimb, 800, "", "", kHill};
		Result before = Run(axle, test, false), after = Run(profile, test, false);
		Print(test, before);
		Print(test, after);
		if (Rank(after) < Rank(before)) {
			failures++;
			std::printf("FAIL: the support column does worse than the axle column on a %.0f degree hill\n", angle);
		}
	}
	std::printf("driven up one uniform face from a standing start for twelve seconds:\n");
	for (float angle : {10.0f, 20.0f, 30.0f}) {
		Case test{angle, 0, 0, 1.00f, kClimb, 0, "", "", kIncline, 12.0f};
		std::vector<Frame> a, b;
		Result before = Run(axle, test, false, &a), after = Run(profile, test, false, &b);
		std::printf("  %4.1f degrees: axle column %6.0f along the face, ride %5.2f, springs %.2f belt %.2f hull %.2f | support column %6.0f, ride %5.2f, springs %.2f belt %.2f hull %.2f\n",
			angle, before.progress / std::cos(angle * 0.0174533f), a.back().ride, before.springShare, before.beltShare, before.hullShare,
			after.progress / std::cos(angle * 0.0174533f), b.back().ride, after.springShare, after.beltShare, after.hullShare);
		if (after.progress < before.progress * 0.99f) {
			failures++;
			std::printf("FAIL: the support column climbs a uniform %.0f degree face less far than the axle column\n", angle);
		}
	}
	std::printf("parked on one uniform face from the start, the last ten of sixteen seconds:\n");
	std::printf("  column  face | ride  moves x      z  pitch | u front/rear  range | sprg  stop  belt  hull | above the face: supports stations spread\n");
	for (float angle : {10.0f, 20.0f, 30.0f, 38.0f, 45.0f}) {
		Case test{angle, 0, 0, 1.00f, kClimb, 0, "", "", kIncline, 16.0f, false};
		test.park = true;
		float ride[2] = {};
		for (int m = 0; m < 2; m++) {
			std::vector<Frame> frames;
			Result r = Run(m ? profile : axle, test, false, &frames);
			float range = std::fmax(Drift(frames, 6.0f, &Frame::frontU), Drift(frames, 6.0f, &Frame::rearU));
			float dx = Drift(frames, 6.0f, &Frame::x), dz = Drift(frames, 6.0f, &Frame::z), dp = Drift(frames, 6.0f, &Frame::pitch);
			ride[m] = frames.back().ride;
			const Frame& last = frames.back();
			std::printf("  %-7s %5.1f | %5.2f %7.3f %6.3f %6.3f | %6.2f/%5.2f %6.3f | %4.2f  %4.2f  %4.2f  %4.2f | %8.2f %8.2f %6.2f\n",
				m ? "support" : "axle", angle, ride[m], dx, dz, dp, last.frontU, last.rearU, range, r.springShare, r.stopShare,
				r.beltShare, r.hullShare, last.supportPlane, last.stationPlane, last.planeSpread);
			if (m && last.planeSpread > kPlaneSpread) {
				failures++;
				std::printf("FAIL: on a uniform %.0f degree face the supports and the stations read different ground planes\n", angle);
			}
			if (m && angle >= 20.0f && (dx > 0.5f || dz > 0.5f || dp > 0.1f || range > 0.1f)) {
				failures++;
				std::printf("FAIL: parked on a %.0f degree face the hull creeps or its springs never settle\n", angle);
			}
		}
		std::printf("    ride height on the face %+.2f against the axle column\n", ride[1] - ride[0]);
	}
	std::printf("driven up at 2 m/s, braked to the park hold once the root passes a quarter of the way up a face 600 high above a 15 degree lead, the last ten of forty seconds:\n");
	for (float angle : {20.0f, 30.0f}) {
		Case test{angle, 600, 15, 0.7f, kClimb, 1500, "", "", kFold, 40.0f};
		test.speed = 2;
		test.parkAtX = 300.0f + 0.25f * (600.0f - 300.0f * std::tan(15.0f * 0.0174533f)) / std::tan(angle * 0.0174533f);
		bool reached = false;
		for (int m = 0; m < 2; m++) {
			std::vector<Frame> frames;
			Result r = Run(m ? profile : axle, test, false, &frames);
			float range = std::fmax(Drift(frames, 30.0f, &Frame::frontU), Drift(frames, 30.0f, &Frame::rearU));
			float dx = Drift(frames, 30.0f, &Frame::x), dz = Drift(frames, 30.0f, &Frame::z), dp = Drift(frames, 30.0f, &Frame::pitch);
			std::printf("  %-7s %5.1f | x %7.1f pitch %5.1f ride %5.2f | moves x %.3f z %.3f pitch %.3f | u %5.2f/%5.2f range %.3f | sprg %4.2f stop %4.2f belt %4.2f hull %4.2f\n",
				m ? "support" : "axle", angle, frames.back().x, frames.back().pitch, frames.back().ride, dx, dz, dp,
				frames.back().frontU, frames.back().rearU, range, r.springShare, r.stopShare, r.beltShare, r.hullShare);
			if (!m) reached = frames.back().x >= test.parkAtX;
			else if (!reached) std::printf("    the hull stops short of the face in both columns, nothing is parked on it\n");
			else if (frames.back().x < test.parkAtX || dx > 0.5f || dz > 0.5f || dp > 0.1f || range > 0.1f) {
				failures++;
				std::printf("FAIL: parked on a %.0f degree face the hull creeps or its springs never settle\n", angle);
			}
		}
	}
	std::printf("met at a held speed, flat ground into a lead slope and a sharp fold into a face 600 high:\n");
	FaceHeader();
	Profile control = axle;
	control.c.allWheelDrive = false;
	control.p = Drivables::BuildDynamicsParameters(control.c);
	int stalled = 0, controlStalls = 0;
	for (float lead : {15.0f, 25.0f})
		for (float face : {38.0f, 42.0f, 45.0f, 48.0f, 50.0f})
			for (float speed : {2.0f, 4.0f}) {
				Case test{face, 600, lead, 0.7f, kClimb, 1500, "", "", kFold, 40.0f};
				test.speed = speed;
				Result before = Run(axle, test, false), after = Run(profile, test, false);
				FaceRow("axle", test, before);
				FaceRow("support", test, after);
				if (face > 45.0f) continue;
				stalled += Rank(before) < 2;
				if (tank) controlStalls += Rank(Run(control, test, false)) < 2;
				if (tank ? Rank(after) < 2 : Rank(after) < Rank(before)) {
					failures++;
					std::printf("FAIL: the support column %s on a %.0f degree face\n", tank ? "does not cross" : "does worse than the axle column", face);
				}
			}
	std::printf("faces to 45 degrees the axle column fails to cross: %d\n", stalled);
	if (tank) std::printf("faces to 45 degrees the rear-drive control fails to cross: %d\n", controlStalls);
	if (tank && !controlStalls) {
		failures++;
		std::printf("FAIL: the axle column no longer reproduces the in-game stall on a steep face\n");
	}
}

enum ParkedKind {
	//stations carry on faces grip holds: the latch's grip stops the creep
	kHolds,
	//a face steeper than grip: the stations slide
	kSlides,
	//a rock under an axle, for whether a corner travel stop carries in a settled park
	kCorner
};

struct ParkedCase {
	const char* name;
	Case test;
	bool axle;
	int kind;
	//the frictionless stations creep over the window, the fault the latch's grip removes
	bool creeps;
};

//seconds a parked case runs and the closing window its creep is read over
constexpr float kParkedTime = 40.0f, kParkedWindow = 10.0f;
//units and degrees a settled hull may move over the window, the parked-face check's, and the weight share its stations must carry
constexpr float kParkedCreep = 0.5f, kParkedPitch = 0.1f, kParkedCarry = 0.02f;
//units a rock's crest lies past the end station it carries and its face stands above that station's running face
constexpr float kRockLead = 3.0f, kRockLift = 2.0f, kRockAngle = 45.0f;

struct ParkedRun {
	float x = 0, z = 0, pitch = 0, total = 0, belt = 0, stop = 0, grip = 0;
};

static ParkedRun Settled(const std::vector<Frame>& frames)
{
	ParkedRun r;
	float from = kParkedTime - kParkedWindow, weight = TrackBeltHull::kMass * kGravity * kFrame;
	r.x = Drift(frames, from, &Frame::x);
	r.z = Drift(frames, from, &Frame::z);
	r.pitch = Drift(frames, from, &Frame::pitch);
	r.total = std::hypot(frames.back().x - frames.front().x, frames.back().z - frames.front().z);
	//a hull that slid off the ground's ends has no finite pose left
	if (!(r.x >= 0) || !(r.z >= 0) || !(r.pitch >= 0) || !std::isfinite(r.total)) r.x = r.z = r.pitch = r.total = INFINITY;
	std::size_t first = (std::size_t)(from / kFrame), count = frames.size() - first;
	for (std::size_t i = first; i < frames.size(); i++) {
		r.belt += frames[i].belt / (weight * count);
		r.stop += frames[i].stop / (weight * count);
		r.grip += frames[i].grip / (weight * count);
	}
	return r;
}

//parked with stations carrying: on frictionless stations the push along a sloping face the park hold removes a frame
//late creeps the hull downhill, under the latch's grip it holds wherever grip covers the face
static void Parked(const Profile& profile)
{
	if (!profile.belts) return;
	float mu = profile.c.gripSoft;
	std::printf("parked forty seconds, the last ten once the hull has settled or toppled, grip %.2f holds faces to %.1f degrees:\n", mu,
		std::atan(mu) * 57.2958f);
	std::printf("  case               column  | springs only: moves x      z  stop | frictionless: moves x       z  total  belt | held: moves x      z  pitch  total  belt  grip\n");
	auto parked = [](int shape, float angle, float height, float crest) {
		Case test{angle, height, crest, 1.00f, kClimb, 0, "", "", shape, kParkedTime, false};
		test.park = true;
		return test;
	};
	//a 45 degree rock under the end station nearest the middle, its crest kRockLead past it and its face kRockLift
	//above the station's running face, low enough to clear the hull's floor
	auto rock = [&](bool nose) {
		const TrackBeltStops::Stop* end = nullptr;
		for (unsigned i = 0; i < profile.stopCount; i++) {
			const TrackBeltStops::Stop& stop = profile.stops[i];
			if (!stop.sprung && (stop.x > 0) == nose && (!end || std::fabs(stop.x) < std::fabs(end->x))) end = &stop;
		}
		float slope = std::tan(kRockAngle * 0.0174533f), side = nose ? 1.0f : -1.0f;
		Case test = parked(kRock, kRockAngle, end->z + kRockLift + kRockLead * slope, end->x - TrackBeltHull::kComX + side * kRockLead);
		test.lift = kRockLift + 1.0f;
		return test;
	};
	float axle = profile.front - TrackBeltHull::kComX;
	const ParkedCase cases[] = {
		{"uniform 38", parked(kIncline, 38, 0, 0), true, kHolds, true},
		{"uniform 45", parked(kIncline, 45, 0, 0), true, kHolds, true},
		{"uniform 52", parked(kIncline, 52, 0, 0), true, kSlides, false},
		{"uniform 55", parked(kIncline, 55, 0, 0), true, kSlides, false},
		{"ridge 10", parked(kRidge, 10, 0, 0), false, kHolds, false},
		{"ridge 20", parked(kRidge, 20, 0, 0), false, kHolds, false},
		{"ridge 30", parked(kRidge, 30, 0, 0), false, kHolds, false},
		{"nose rock 45", rock(true), false, kHolds, false},
		{"tail rock 45", rock(false), false, kHolds, false},
		{"front axle rock 15", parked(kRock, 45, 15, axle), false, kCorner, false},
		{"front axle rock 22", parked(kRock, 45, 22, axle), false, kCorner, false},
	};
	for (const ParkedCase& item : cases) {
		Profile held = profile, slick, bare;
		held.axleColumn = item.axle;
		slick = bare = held;
		slick.grip = false;
		bare.belts = false;
		std::vector<Frame> a, b, c;
		Run(bare, item.test, false, &a);
		Run(slick, item.test, false, &b);
		Run(held, item.test, false, &c);
		ParkedRun springs = Settled(a), before = Settled(b), after = Settled(c);
		std::printf("  %-18s %-7s | %13.3f %6.3f %5.2f | %13.1f %7.1f %6.1f %5.2f | %9.3f %6.3f %6.3f %6.1f %5.2f %5.2f\n", item.name,
			item.axle ? "axle" : "support", springs.x, springs.z, springs.stop, std::fmin(before.x, 99999.0f),
			std::fmin(before.z, 99999.0f), std::fmin(before.total, 99999.0f), before.belt, after.x, after.z, after.pitch,
			after.total, after.belt, after.grip);
		if (item.creeps && !(before.x > kParkedCreep)) {
			failures++;
			std::printf("FAIL: %s on frictionless stations no longer creeps, the fault this case shows is gone\n", item.name);
		}
		if (item.kind == kHolds && (after.x > kParkedCreep || after.z > kParkedCreep || after.pitch > kParkedPitch)) {
			failures++;
			std::printf("FAIL: parked %s with its stations gripping, the hull still creeps\n", item.name);
		}
		if (item.kind == kHolds && !(after.belt > kParkedCarry)) {
			failures++;
			std::printf("FAIL: parked %s, the stations carry %.3f of the weight, the case no longer loads them\n", item.name, after.belt);
		}
		if (item.kind == kSlides && (!(after.x > kParkedCreep) || springs.x > kParkedCreep || !(before.x > after.x))) {
			failures++;
			std::printf("FAIL: on %s, steeper than grip, the gripping stations should slide, slower than frictionless ones, the springs alone hold\n",
				item.name);
		}
		if (item.kind == kCorner && (springs.stop > 0 || springs.x > kParkedCreep)) {
			failures++;
			std::printf("FAIL: on %s a corner travel stop carries in a settled park or the springs creep\n", item.name);
		}
	}
}

int main(int argc, char** argv)
{
	Profile profile;
	if (argc >= 3 && !std::strcmp(argv[1], "--profile")) {
		profile.name = argv[2];
		argc -= 2;
		argv += 2;
	}
	if (!LoadProfile(profile.name, profile.c, profile.p)) {
		std::printf("FAIL: [%s] not found in config/NewVegasDrivables.ini\n", profile.name);
		return 1;
	}
	if (!profile.c.tracked || std::fabs(profile.c.mass - TrackBeltHull::kMass) > 1.0f) {
		std::printf("FAIL: [%s] is not the tracked %.0f kg hull the proxy carries\n", profile.name, TrackBeltHull::kMass);
		return 1;
	}
	Axles(profile.c, profile.front, profile.rear, profile.half);
	//drivables/TrackBeltSupport.cpp Bind leaves a belt that does not fit without stops
	profile.belts = BuildStops(profile);
	for (int i = 1; i < argc; i++) {
		if (!std::strcmp(argv[i], "--off")) profile.belts = false;
		if (!std::strcmp(argv[i], "--axle")) profile.axleColumn = true;
		if (!std::strcmp(argv[i], "--slick")) profile.grip = false;
	}
	std::printf("%s: corners %+.1f/%+.1f half %.1f, wheels %.1f/%.1f, rest %.0f, travel %.0f, %.1f Hz, com %+.1f/%.1f, pitch inertia %.0f kg m2, %d outline points, belt stops %s\n",
		profile.name, profile.front, -profile.rear, profile.half, profile.c.wheelRadF, profile.c.wheelRadR, profile.c.restLenF,
		profile.c.travelF, profile.c.rideFrequencyHz, TrackBeltHull::kComX, TrackBeltHull::kComZ,
		TrackBeltHull::kPitchInertia, TrackBeltHull::kCount, profile.belts ? "on" : "off");
	if (argc >= 6 && argv[1][0] != '-') {
		Case test{(float)std::atof(argv[1]), (float)std::atof(argv[2]), (float)std::atof(argv[3]),
			(float)std::atof(argv[4]), std::atoi(argv[5]), argc > 6 && argv[6][0] != '-' ? (float)std::atof(argv[6]) : 300.0f, ""};
		Header();
		Result r = Run(profile, test, true);
		Print(test, r);
		std::printf("  ground %.1f/%.1f u %.1f/%.1f front drive %.0f rear drive %.0f\n", r.frontGround, r.rearGround,
			r.frontU, r.rearU, r.frontDrive, r.rearDrive);
		return 0;
	}
	if (argc >= 8 && !std::strcmp(argv[1], "--grid")) {
		std::vector<float> lists[6];
		for (int i = 0; i < 6; i++)
			for (char* item = std::strtok(argv[i + 2], ","); item; item = std::strtok(nullptr, ","))
				lists[i].push_back((float)std::atof(item));
		Header();
		for (float route : lists[4])
			for (float angle : lists[0])
				for (float height : lists[1])
					for (float crest : lists[2])
						for (float friction : lists[3])
							for (float runup : lists[5]) {
								Case test{angle, height, crest, friction, (int)route, runup, ""};
								Print(test, Run(profile, test, false));
							}
		return 0;
	}
	if (!std::strcmp(profile.name, "Vehicle39")) Baseline(profile);
	Suite(profile);
	Parked(profile);
	std::printf("against frictionless stations: %d runs, %d bit-identical, %d parked runs parting no sooner than a station carries under the latch, %d solved grips of which %d push along the slip they act on or past grip, the most slip left along one %.1e m/s\n",
		s_gripRuns, s_gripSame, s_gripParted, s_gripRows, s_gripWrong, s_gripAlong);
	if (s_gripWrong || (profile.belts && profile.grip && (!s_gripParted || !s_gripRows))) {
		failures++;
		std::printf("FAIL: the latch's grip adds slip, exceeds grip or never acts\n");
	}
	if (failures) {
		std::printf("track belt replay %s: %d checks failed\n", profile.name, failures);
		return 1;
	}
	std::printf("track belt replay %s: every check holds\n", profile.name);
	return 0;
}
