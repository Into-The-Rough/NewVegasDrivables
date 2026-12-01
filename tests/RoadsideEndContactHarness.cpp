#include <cassert>
#include <cmath>
#include <cstdio>
#include "../dynamics/RoadsideContact.h"

using RoadsideContact::EndContact;

static bool Hit(const BumperContact::Binding& b, float x, float y, float z, float ox, float oy, float oz)
{
	float length = std::sqrt(ox*ox + oy*oy + oz*oz);
	const float local[3] = {x, y, z}, outward[3] = {ox/length, oy/length, oz/length};
	return EndContact(b, local, outward);
}

int main()
{
	BumperContact::Binding buggy;
	buggy.refID = 0xFF002986; buggy.length[0] = -169.5f; buggy.length[1] = 189.5f;
	//the recorded hits: a post met by the bumper and a gate arm met by the sloped nose
	assert(Hit(buggy, 183.3f, -28.5f, 45.1f, .825f, -.42f, .377f));
	assert(Hit(buggy, 171.7f, -55.2f, 57.8f, .47f, 0, .8827f));
	assert(Hit(buggy, -160, 10, 40, -1, 0, .3f));
	//the ground ahead of or under the car, near-vertical roof touches, sideswipes and mid-hull contacts are not strikes
	assert(!Hit(buggy, 183, 0, 10, .5f, 0, -.866f));
	assert(!Hit(buggy, 183, 0, 10, 0, 0, -1));
	assert(!Hit(buggy, 183, 0, 90, .1f, 0, .995f));
	assert(!Hit(buggy, 183, 60, 40, .3f, 1, 0));
	assert(!Hit(buggy, 0, 0, 40, 1, 0, 0));
	assert(!Hit(buggy, 183, 0, 40, -1, 0, 0));
	BumperContact::Binding unbound;
	assert(!Hit(unbound, 183, 0, 40, 1, 0, 0));
	puts("roadside end contact PASS: bumper and sloped-nose strikes at either hull end; ground, roof, side and mid-hull touches refused");
}
