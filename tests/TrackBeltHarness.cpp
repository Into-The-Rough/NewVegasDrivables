#include "../dynamics/TrackBelt.h"
#include "../dynamics/TrackBeltStops.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace TrackBelt;

static void Check(bool ok, const char* reason)
{
	if (!ok) {
		std::fprintf(stderr, "FAIL: %s\n", reason);
		std::exit(1);
	}
}

static float Distance(const Vector* chain, unsigned count, Vector p)
{
	float best = std::numeric_limits<float>::max();
	for (unsigned i = 0; i + 1 < count; i++) {
		float dx = chain[i + 1].x - chain[i].x, dz = chain[i + 1].z - chain[i].z;
		float length = dx * dx + dz * dz;
		float t = length > 0 ? ((p.x - chain[i].x) * dx + (p.z - chain[i].z) * dz) / length : 0;
		t = (std::max)(0.0f, (std::min)(1.0f, t));
		best = (std::min)(best, std::hypot(p.x - chain[i].x - t * dx, p.z - chain[i].z - t * dz));
	}
	return best;
}

static float HeightAt(const Vector* chain, unsigned count, float x)
{
	for (unsigned i = 0; i + 1 < count; i++)
		if (chain[i + 1].x > chain[i].x && x >= chain[i].x && x <= chain[i + 1].x)
			return chain[i].z + (chain[i + 1].z - chain[i].z) * (x - chain[i].x) / (chain[i + 1].x - chain[i].x);
	return std::numeric_limits<float>::quiet_NaN();
}

static bool Same(const Station& a, const Station& b)
{
	return !std::memcmp(&a.point, &b.point, sizeof(Vector)) && !std::memcmp(&a.tangent, &b.tangent, sizeof(Vector))
		&& !std::memcmp(&a.outward, &b.outward, sizeof(Vector)) && a.sprung == b.sprung;
}

static void CheckBelt(const char* name, const Vector* links, unsigned count, float rear, float front, bool print)
{
	Vector chain[kMaxPoints];
	unsigned length = LowerChain(links, count, chain);
	Check(length >= 3, "measured belt has a lower run");
	unsigned tail = 0, nose = 0;
	for (unsigned i = 0; i < count; i++) {
		if (links[i].x < links[tail].x || (links[i].x == links[tail].x && links[i].z < links[tail].z)) tail = i;
		if (links[i].x > links[nose].x || (links[i].x == links[nose].x && links[i].z > links[nose].z)) nose = i;
	}
	Check(chain[0].x == links[tail].x && chain[0].z == links[tail].z, "run starts at the rearmost link");
	Check(std::hypot(chain[length - 1].x - links[nose].x, chain[length - 1].z - links[nose].z) < kSameLink,
		"run ends at the foremost link");
	for (unsigned i = 0; i + 1 < length; i++) Check(chain[i + 1].x >= chain[i].x, "run is ordered tail to nose");
	for (unsigned i = 0; i + 2 < length; i++) {
		const Vector &a = chain[i], &b = chain[i + 1], &c = chain[i + 2];
		float cross = (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
		Check(cross > 0, "every run vertex is a convex corner");
	}
	for (unsigned i = 0; i < count; i++) {
		float z = HeightAt(chain, length, links[i].x);
		Check(!(z > links[i].z + .0005f), "no link hangs below the run");
	}
	Station stations[kStations], thick[kStations];
	Check(Stations(chain, length, rear, front, 0, stations) == kStations, "stations cover the run");
	Check(Run(links, count, rear, front, 0, thick) == kStations, "run builds the same stations");
	for (unsigned i = 0; i < kStations; i++)
		Check(Same(stations[i], thick[i]), "run matches chain then stations");
	Check(Stations(chain, length, rear, front, 2, thick) == kStations, "thick belt stations");
	unsigned sprung = 0;
	for (unsigned i = 0; i < kStations; i++) {
		const Station& s = stations[i];
		Check(Distance(chain, length, s.point) < .001f, "station lies on the run");
		Check(i == 0 || s.point.x > stations[i - 1].point.x, "stations are ordered tail to nose");
		Check(std::fabs(s.tangent.x * s.tangent.x + s.tangent.z * s.tangent.z - 1) < 1e-5f && s.tangent.y == 0,
			"tangent has unit length in the side plane");
		Check(std::fabs(s.tangent.x * s.outward.x + s.tangent.z * s.outward.z) < 1e-5f, "outward is normal to the run");
		Check(s.tangent.x >= 0 && s.outward.z <= 0, "tangent runs tail to nose and outward faces away from the loop");
		bool inside = s.point.x >= rear - .001f && s.point.x <= front + .001f;
		Check(s.sprung == inside, "sprung flag follows the support span");
		Check(s.sprung || s.point.x < rear - 1 || s.point.x > front + 1, "end-run stations sit clear of the supports");
		sprung += s.sprung;
		Vector offset = Add(thick[i].point, s.point, -1);
		Check(std::fabs(offset.x - 2 * s.outward.x) < 1e-4f && std::fabs(offset.z - 2 * s.outward.z) < 1e-4f,
			"thickness moves the station along its outward normal");
	}
	Check(sprung == kSpanStations, "span station count");
	Check(stations[0].point.x == chain[0].x && stations[0].point.z == chain[0].z, "first station is the tail end");
	Vector end = stations[kStations - 1].point;
	Check(std::fabs(end.x - chain[length - 1].x) < .001f && std::fabs(end.z - chain[length - 1].z) < .001f,
		"last station is the nose end");
	Check(std::fabs(stations[kEndStations].point.x - rear) < .001f
			&& std::fabs(stations[kEndStations + kSpanStations - 1].point.x - front) < .001f,
		"span stations start and end at the supports");
	float endTail = stations[kEndStations].point.x - stations[0].point.x;
	float endNose = stations[kStations - 1].point.x - stations[kEndStations + kSpanStations - 1].point.x;
	float spacingSpan = (front - rear) / (kSpanStations - 1);
	Check(endTail / kEndStations < spacingSpan && endNose / kEndStations < spacingSpan,
		"end runs are sampled denser than the span");
	if (!print) return;
	for (unsigned i = 0; i < length; i++) std::printf("chain %s %.4f %.4f %.4f\n", name, chain[i].x, chain[i].y, chain[i].z);
	for (unsigned i = 0; i < kStations; i++) {
		const Station& s = stations[i];
		std::printf("station %s %u %.4f %.4f %.4f %.4f %.4f %.4f %.4f %d\n", name, i, s.point.x, s.point.y, s.point.z,
			s.tangent.x, s.tangent.z, s.outward.x, s.outward.z, s.sprung ? 1 : 0);
	}
}

static void Synthetic()
{
	Vector loop[] = {{-100, 50, 0}, {100, 50, 0}, {130, 50, 30}, {140, 50, 60}, {130, 50, 90}, {100, 50, 100},
		{-100, 50, 100}, {-130, 50, 90}, {-140, 50, 60}, {-130, 50, 30}, {0, 50, 0}, {50, 50, .001f}};
	unsigned count = sizeof(loop) / sizeof(*loop);
	CheckBelt("synthetic", loop, count, -90, 90, false);
	Vector chain[kMaxPoints];
	unsigned length = LowerChain(loop, count, chain);
	Check(length == 6, "collinear links are not corners");
	Vector reversed[16], shifted[16], doubled[32];
	for (unsigned i = 0; i < count; i++) {
		reversed[count - 1 - i] = loop[i];
		shifted[i] = Add(loop[i], {300, -20, 7}, 1);
		doubled[2 * i] = doubled[2 * i + 1] = loop[i];
	}
	Station a[kStations], b[kStations], c[kStations], d[kStations];
	Check(Run(loop, count, -90, 90, 0, a) && Run(reversed, count, -90, 90, 0, b) && Run(shifted, count, 210, 390, 0, c)
			&& Run(doubled, 2 * count, -90, 90, 0, d),
		"order, translation and repeated links keep coverage");
	for (unsigned i = 0; i < kStations; i++) {
		Check(Same(a[i], b[i]), "link order does not change the stations");
		Check(Same(a[i], d[i]), "repeated links do not change the stations");
		Check(std::fabs(c[i].point.x - a[i].point.x - 300) < 1e-3f && std::fabs(c[i].point.z - a[i].point.z - 7) < 1e-3f
				&& c[i].sprung == a[i].sprung,
			"stations follow a translated belt");
		Check(a[i].point.y == 50 && c[i].point.y == 30, "stations sit at the belt's mean y");
	}
	Station out[kStations];
	Check(!Run(loop, 2, -90, 90, 0, out), "two links reject");
	Check(!Run(loop, kMaxPoints + 1, -90, 90, 0, out), "oversized belt rejects");
	Check(!Run(nullptr, 12, -90, 90, 0, out), "missing links reject");
	Check(!Run(loop, count, 90, -90, 0, out) && !Run(loop, count, 10, 10, 0, out), "inverted or empty span rejects");
	Check(!Run(loop, count, -150, 90, 0, out) && !Run(loop, count, -90, 150, 0, out), "span beyond the run rejects");
	Check(!Run(loop, count, -140, 90, 0, out), "span reaching the tail end rejects");
	float nan = std::numeric_limits<float>::quiet_NaN();
	Check(!Run(loop, count, nan, 90, 0, out) && !Run(loop, count, -90, 90, nan, out), "non-finite span or thickness rejects");
	Vector flat[] = {{-100, 0, 0}, {100, 0, .5f}, {0, 0, .2f}};
	Check(!Run(flat, 3, -50, 50, 0, out), "a belt under a unit tall rejects");
	Vector broken[16];
	std::memcpy(broken, loop, sizeof(loop));
	broken[4].z = nan;
	Check(!Run(broken, count, -90, 90, 0, out), "non-finite link rejects");
	broken[4].z = std::numeric_limits<float>::infinity();
	Check(!Run(broken, count, -90, 90, 0, out), "infinite link rejects");
}

//the belt stops a side keeps, their rest clearance and their contact rules, dynamics/TrackBeltStops.h
static void StopsSynthetic()
{
	using namespace TrackBeltStops;
	Station stations[kStations];
	for (unsigned i = 0; i < kStations; i++) {
		stations[i].point = {-150.0f + 30.0f * i, 50, i < kEndStations || i >= kEndStations + kSpanStations ? 10.0f : 0.5f};
		stations[i].sprung = i >= kEndStations && i < kEndStations + kSpanStations;
	}
	Stop stops[kPerSide];
	Check(Build(stations, kStations, -0.25f, 6, 2, 28, 26, stops) == kPerSide, "a side keeps every station but its two supports");
	for (unsigned i = 0; i < kPerSide; i++) Check(stops[i].x != -150.0f + 30.0f * kEndStations && stops[i].x != -150.0f + 30.0f * (kEndStations + kSpanStations - 1), "support stations are the corner stops");
	Check(stops[3].sprung && stops[3].travel == TravelStopCore::kMinTravel && stops[3].reach == 26 && std::fabs(stops[3].z - 0.25f) < 1e-6f,
		"a rear span station rises by the rear travel or the corner stops' shortest, from the springs' rest plane");
	Check(stops[5].sprung && stops[5].travel == 6 && stops[5].reach == 28, "a front span station");
	Check(!stops[0].sprung && stops[0].travel == 0 && !stops[8].sprung && stops[8].travel == 0, "end stations stop at no travel");
	Check(Build(stations, kStations - 1, 0, 6, 6, 28, 28, stops) == 0 && Build(nullptr, kStations, 0, 6, 6, 28, 28, stops) == 0, "a short or missing run builds nothing");
	Build(stations, kStations, 0, 6, 6, 28, 28, stops);
	Check(Check(stops, kPerSide) == kFits, "a belt clear of the plane with its end runs above its ground run fits");
	stops[1].z = 0.5f + kSameLink * 0.5f;
	Check(Check(stops, kPerSide) == kGroundRun, "an end station level with the ground run is ground run belt");
	Build(stations, kStations, 0, 6, 6, 28, 28, stops);
	for (unsigned i = 3; i < 6; i++) stops[i].z = -2;
	stops[0].z = -0.1f;
	Check(Check(stops, kPerSide) == kBuried, "an end station below the rest plane carries the hull at rest");
	Build(stations, kStations, 0, 6, 6, 28, 28, stops);
	stops[4].z = -6.5f;
	Check(Check(stops, kPerSide) == kBuried, "a span station deeper than its travel carries the hull at rest");
	stops[4].z = -5.5f;
	Check(Check(stops, kPerSide) == kFits, "a span station within its travel of the plane does not");
	Check(Check(stops, 0) == kBuried, "no stations do not fit");
	Stop sprung;
	sprung.travel = 6;
	sprung.reach = 28;
	Check(Ceiling(sprung, 10) == 44 && Gap(sprung, 10, 12) == 4, "ceiling and gap of a sprung station");
	Check(Engages(sprung, -14) && !Engages(sprung, -14.01f), "a step past half the wheel radius is the hull's");
	float n[3];
	Check(FaceNormal(0, 0, -2, n) && n[2] == 1, "a downward face normal turns up");
	Check(FaceNormal(0.6f, 0, 0.8f, n) && std::fabs(n[0] - 0.6f) < 1e-6f, "a face a wheel stands on");
	Check(!FaceNormal(0.9f, 0, 0.4f, n) && !FaceNormal(0, 0, 0, n), "a wall or no normal is not ground");
	float up[3] = {0, 0, 1}, tilted[3] = {0.6f, 0, 0.8f};
	Check(Allowed(2, up, 0.5f, 1) == 4 && std::fabs(Allowed(2, tilted, 0.5f, 1) - 3.2f) < 1e-5f, "a clear stop allows its normal gap");
	Check(Allowed(-0.2f, up, 0.5f, 1) == -0.4f && Allowed(-5, up, 0.5f, 1) == -1, "a pressed stop is eased out no faster than the recovery");
}

int main(int argc, char** argv)
{
	Synthetic();
	StopsSynthetic();
	unsigned belts = 0;
	for (int arg = 1; arg < argc; arg++) {
		FILE* file = std::fopen(argv[arg], "r");
		Check(file != nullptr, "belt fixture opens");
		char name[64];
		float rear, front, thickness, ground, travel[2], radius[2];
		unsigned count;
		while (std::fscanf(file, "%63s %f %f %u %f %f %f %f %f %f", name, &rear, &front, &count, &thickness, &ground,
				   &travel[0], &travel[1], &radius[0], &radius[1])
			== 10) {
			Check(count >= 3 && count <= kMaxPoints, "fixture belt size");
			Vector links[kMaxPoints];
			for (unsigned i = 0; i < count; i++)
				Check(std::fscanf(file, "%f %f %f", &links[i].x, &links[i].y, &links[i].z) == 3, "fixture link reads");
			CheckBelt(name, links, count, rear, front, true);
			Station stations[kStations];
			TrackBeltStops::Stop stops[TrackBeltStops::kPerSide];
			unsigned built = TrackBeltStops::Build(stations, Run(links, count, rear, front, thickness, stations), ground,
				travel[0], travel[1], radius[0], radius[1], stops);
			Check(built == TrackBeltStops::kPerSide, "measured belt builds its stops");
			std::printf("stops %s %d", name, (int)TrackBeltStops::Check(stops, built));
			for (unsigned i = 0; i < built; i++) std::printf(" %.4f %.4f %d", stops[i].x, stops[i].z, stops[i].sprung ? 1 : 0);
			std::printf("\n");
			belts++;
		}
		std::fclose(file);
	}
	std::printf("PASS: synthetic belt, order, translation, repeats, rejections and %u measured belts\n", belts);
}
