#include "../dynamics/TruckStance.h"
#include <cstdio>
#include <limits>

static int failures = 0;
static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

int main()
{
	TruckStance::Wheel wheels[6];
	for (auto& wheel : wheels) { wheel.up = 14; wheel.down = 14; }
	TruckStance::Pose pose;
	Check(TruckStance::Solve(wheels, pose) && pose.rootDelta == 0,
		"healthy level truck retains its datum");
	float ground[6] = {6.2f, 2.4f, 10.2f, -3.8f, 11.6f, -2.4f};
	for (int i = 0; i < 6; i++) wheels[i].clearance = -ground[i];
	bool solved = TruckStance::Solve(wheels, pose), contact = solved;
	for (int i = 0; i < 6; i++)
		contact &= std::fabs(pose.rootDelta + pose.travel[i] - ground[i]) < 0.001f;
	Check(contact, "all six contacts land on uneven ground instead of a centre-only datum");
	for (int i = 0; i < 6; i++) {
		wheels[i].travel = pose.travel[i];
		wheels[i].clearance = 0;
	}
	TruckStance::Pose again;
	Check(TruckStance::Solve(wheels, again) && std::fabs(again.rootDelta) < 0.001f,
		"repeated settle does not accumulate root lift");
	for (auto& wheel : wheels) { wheel.travel = 0; wheel.clearance = -100; }
	Check(!TruckStance::Solve(wheels, again), "large recovery is refused before any pose publication");
	for (auto& wheel : wheels) wheel.clearance = 0;
	wheels[5].clearance = -80;
	Check(!TruckStance::Solve(wheels, again), "unreachable tandem contact cannot stretch the suspension");
	wheels[5].clearance = std::numeric_limits<float>::quiet_NaN();
	Check(!TruckStance::Solve(wheels, again), "invalid query cannot poison a parked pose");
	wheels[5].clearance = 0;
	wheels[0].axisZ = -1;
	Check(!TruckStance::Solve(wheels, again), "rolled truck is left to existing recovery ownership");
	wheels[0].axisZ = 0.97f;
	for (int i = 0; i < 6; i++) wheels[i].clearance = -ground[i];
	contact = TruckStance::Solve(wheels, pose);
	for (int i = 0; i < 6; i++)
		contact &= std::fabs(pose.rootDelta + pose.travel[i] * wheels[i].axisZ - ground[i]) < 0.001f;
	Check(contact, "slope conversion respects the suspension axis instead of assuming world z");
	return failures ? 1 : 0;
}
