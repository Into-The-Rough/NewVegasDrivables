#include "../drivables/StuntXPPolicy.h"

#include <cstdio>

using namespace Drivables::StuntXPPolicy;
using Drivables::RideControls::Ride;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static unsigned Pay(float base, float grade, unsigned done, float records = 0)
{
	return Total(FeatValue(base, grade, done), records);
}

int main()
{
	//the big loop pays the top band first time and settles at a tenth
	unsigned big = Band(kLoop, 28.8f, false), small = Band(kLoop, 16.9f, false);
	Check(big == 5 && small == 4, "loops band by height");
	unsigned run[6];
	for (unsigned i = 0; i < 6; i++) run[i] = Pay(kLadder[big - 1], LoopGrade(LoopJudge::kClean), i);
	Check(run[0] == 50 && run[1] == 25 && run[2] == 13 && run[3] == 6 && run[4] == 5 && run[5] == 5, "repeats halve to a tenth");
	Check(Pay(kLadder[0], 1, 20) == 1, "a small stunt never pays below 1");
	Check(Pay(kLadder[small - 1], LoopGrade(LoopJudge::kScraped), 0) == 25, "a scraped loop pays less");
	//a bicycle's big jump is a car's small one
	float jump = 8;
	Check(Band(*StatBands(Ride::Bicycle, Drivables::RecordsPolicy::Stat::JumpHeight), jump, false) == 5
		&& Band(*StatBands(Ride::Car, Drivables::RecordsPolicy::Stat::JumpHeight), jump, false) == 3, "bands follow the ride type");
	Check(Band(kLowestPull, 6, true) == 4 && Band(kLowestPull, 40, true) == 0, "a lower pull is the better band");
	Check(Band(kTurns, 1, false) == 3 && Band(kTurns, 0, false) == 0, "one flip is band three");
	Check(!StatBands(Ride::Car, Drivables::RecordsPolicy::Stat::TopSpeed)
		&& !StatBands(Ride::Car, Drivables::RecordsPolicy::Stat::RunOver), "speed and run-over pay by record only");
	//the cap covers the stunt and its records together
	Check(Pay(50, 1, 0, kTypeRecord * 3) == 50 && Pay(10, 1, 0, kTypeRecord) == 25, "records add under the cap");
	Check(Total(0, kVehicleRecord) == 3 && Total(0, 0) == 0, "a record alone pays its bonus");
	Check(JumpGrade(JumpJudge::kWipeout) == 0 && Pay(50, JumpGrade(JumpJudge::kWipeout), 0) == 0, "a wipeout pays nothing");
	Check(QuietRecord(10000, 11000) && !QuietRecord(10000, 10500) && !QuietRecord(0, 5000), "quiet records need a real margin");
	Check(VehicleRecord(Drivables::RecordsPolicy::Stat::LongestJump, 20, 23) && !VehicleRecord(Drivables::RecordsPolicy::Stat::LongestJump, 20, 20.5f),
		"a vehicle record needs the card margin");
	Check(StatKey(Ride::Car, Drivables::RecordsPolicy::Stat::Flips, 3) != StatKey(Ride::Bicycle, Drivables::RecordsPolicy::Stat::Flips, 3)
		&& StatKey(Ride::Car, Drivables::RecordsPolicy::Stat::Flips, 3) != StatKey(Ride::Car, Drivables::RecordsPolicy::Stat::Flips, 4),
		"repeats count per ride type and band");
	printf(failures ? "stunt xp: %d FAILED\n" : "stunt xp ok\n", failures);
	return failures != 0;
}
