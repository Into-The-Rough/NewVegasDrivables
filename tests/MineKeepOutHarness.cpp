#include "../dynamics/MineKeepOut.h"
#include <cmath>
#include <cstdio>

using namespace MineKeepOut;

struct P {
	float x = 0, y = 0, z = 0;
};

static unsigned failures = 0;

static void Check(bool result, const char* name)
{
	std::printf("%s %s\n", result ? "PASS" : "FAIL", name);
	if (!result) ++failures;
}

static bool Near(float a, float b, float within = .01f)
{
	return std::fabs(a - b) <= within;
}

//the gap from a side course's flank to the cut's box, measured the way the journey controls measure a wreck's corners
static float SideGap(const Cut& cut, P begin, P end, int side, float halfWidth)
{
	float span = std::hypot(end.x - begin.x, end.y - begin.y), nearest = INFINITY;
	for (const auto& corner : cut.corners)
		nearest = std::fmin(nearest, -side * ((corner.x - begin.x) * (end.y - begin.y) - (corner.y - begin.y) * (end.x - begin.x)) / span);
	return nearest - halfWidth;
}

int main()
{
	const P from{0, 0, 0}, mid{0, 500, 0}, target{0, 1000, 0};
	const float halfWidth = 35;
	Mine ahead{7, 1, 0, 600, 0, 200};
	Cut cut = Nearest(from, mid, target, halfWidth, 1, &ahead, 1);
	Check(cut.refID == 7 && Near(cut.room, 400) && cut.mine.refID == 7, "a mine dead ahead cuts the lane its radius short of it");
	Mine close{8, 1, 0, 150, 0, 200};
	Check(Nearest(from, mid, target, halfWidth, 1, &close, 1).room == 0, "one whose keep-out the ride is already at leaves it no room");
	Mine beside{9, 1, halfWidth + 200 + 1, 600, 0, 200};
	Check(!Nearest(from, mid, target, halfWidth, 1, &beside, 1).refID, "a mine beside the lane beyond its half width and radius leaves it open");
	beside.x = halfWidth + 200 - 1;
	Check(Nearest(from, mid, target, halfWidth, 1, &beside, 1).refID == 9, "one whose keep-out reaches inside the half width cuts it");
	Mine behind{10, 1, 0, -100, 0, 200}, alongside{11, 1, 60, -10, 0, 200};
	Check(!Nearest(from, mid, target, halfWidth, 1, &behind, 1).refID && !Nearest(from, mid, target, halfWidth, 1, &alongside, 1).refID,
		"a mine behind the ride, or just behind its middle beside it, is left behind");
	Mine above{12, 1, 0, 600, 200 + kHeightGate + 1, 200}, below{13, 1, 0, 600, -(200 + kHeightGate + 1), 200}, level{14, 1, 0, 600, 200 + kHeightGate - 1, 200};
	Check(!Nearest(from, mid, target, halfWidth, 1, &above, 1).refID && !Nearest(from, mid, target, halfWidth, 1, &below, 1).refID,
		"a mine far above or below the lane is out of the rider's reach");
	Check(Nearest(from, mid, target, halfWidth, 1, &level, 1).refID == 14, "one within the height gate counts");
	Mine elsewhere{15, 2, 0, 600, 0, 200}, inert{16, 1, 0, 600, 0, 0};
	Check(!Nearest(from, mid, target, halfWidth, 1, &elsewhere, 1).refID && !Nearest(from, mid, target, halfWidth, 1, &inert, 1).refID,
		"a mine in another worldspace or cell, or one with no reach, is no keep-out");
	Mine field[4] = {{20, 1, 0, 800, 0, 100}, {21, 1, 0, 400, 0, 100}, {22, 1, 0, 600, 0, 100}, {23, 1, 0, 500, 0, 300}};
	cut = Nearest(from, mid, target, halfWidth, 1, field, 3);
	Check(cut.refID == 21 && Near(cut.room, 300), "the nearest of several wins");
	cut = Nearest(from, mid, target, halfWidth, 1, field, 4);
	Check(cut.refID == 23 && Near(cut.room, 200), "nearest by where its keep-out begins, not by where it stands");
	Mine past{24, 1, 0, 1100, 0, 200};
	cut = Nearest(from, mid, target, halfWidth, 1, &past, 1);
	Check(cut.refID == 24 && Near(cut.room, 800), "a keep-out reaching back over the lane's end cuts it there");
	//a lane bending at its middle, its sweep measured on the straight range's scale
	const P bend{500, 1000, 0};
	const float total = 500 + std::hypot(500.0f, 500.0f), range = std::hypot(500.0f, 1000.0f);
	Mine onBend{25, 1, 300 / std::sqrt(2.0f), 500 + 300 / std::sqrt(2.0f), 0, 100};
	cut = Nearest(from, mid, bend, halfWidth, 1, &onBend, 1);
	Check(cut.refID == 25 && Near(cut.room, 800 * range / total - 100, .05f), "a mine past the bend is measured along both parts of the lane");
	//a square box about the disc, the side gap from a parallel course is its clearance of the disc
	cut = Nearest(from, mid, target, halfWidth, 1, &ahead, 1);
	float clear = SideGap(cut, {-(halfWidth + 200 + 20), 300, 0}, {-(halfWidth + 200 + 20), 1000, 0}, -1, halfWidth);
	float short_ = SideGap(cut, {-(halfWidth + 200 - 20), 300, 0}, {-(halfWidth + 200 - 20), 1000, 0}, -1, halfWidth);
	float right = SideGap(cut, {halfWidth + 200 + 20, 300, 0}, {halfWidth + 200 + 20, 1000, 0}, 1, halfWidth);
	Check(Near(clear, 20) && short_ < 0 && Near(right, 20), "a side course clear of the disc has a positive side gap, one that is not has none");
	//the box turns with the lane, a diagonal course parallel to a diagonal lane measures the disc the same
	const float s = std::sqrt(.5f);
	Mine diagonal{26, 1, 600 * s, 600 * s, 0, 200};
	cut = Nearest(P{0, 0, 0}, P{500 * s, 500 * s, 0}, P{1000 * s, 1000 * s, 0}, halfWidth, 1, &diagonal, 1);
	const float d = halfWidth + 200 + 20;
	float slant = SideGap(cut, {300 * s - d * s, 300 * s + d * s, 0}, {1000 * s - d * s, 1000 * s + d * s, 0}, -1, halfWidth);
	Check(cut.refID == 26 && Near(slant, 20, .05f), "the box is square to the lane, its corners give a diagonal course the disc's own clearance");
	Check(cut.corners[0].z == -200 && cut.corners[7].z == 200, "the box stands the radius above and below the mine");
	std::printf("%s\n", failures ? "mine keep-out harness failed" : "mine keep-out harness passed");
	return failures ? 1 : 0;
}
