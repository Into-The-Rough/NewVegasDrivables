#include "../drivables/HorseExperiencePolicy.h"
#include "../drivables/HorseStamina.h"
#include <cassert>
#include <limits>
#include <cstdio>

int main()
{
	using namespace HorseExperiencePolicy;
	auto horse = Generate(0x01001234);
	auto reordered = Generate(0x7A001234);
	assert(Valid(horse) && horse.speed == reordered.speed && horse.nerve == reordered.nerve);
	struct AllowanceCase { unsigned bond; int peaceful, combat; };
	const AllowanceCase allowances[] = {
		{0, 2, 3}, {2499, 2, 3}, {2500, 3, 4}, {4999, 3, 4},
		{5000, 3, 6}, {7499, 3, 6}, {7500, 4, 8}, {10000, 4, 8}
	};
	for (const auto& row : allowances) {
		State bonded = horse;
		bonded.bond = row.bond;
		for (unsigned nerve = 1; nerve <= 5; ++nerve) {
			bonded.nerve = nerve;
			assert(FriendlyHitAllowance(bonded, false) == row.peaceful);
			assert(FriendlyHitAllowance(bonded, true) == row.combat);
		}
	}
	State timid = { 3, 3, 1 }, brave = { 3, 3, 5 };
	assert(Panic(brave, .40f).seconds == 0 && Panic(timid, .40f).seconds > 0);
	brave.bond = kMaximumBond;
	assert(Panic(brave, .55f).seconds == 0);
	assert(Panic(brave, 1).seconds > 0 && Panic(brave, 1).seconds < Panic(timid, 1).seconds);
	assert(Panic(brave, 1).riderControl > Panic(timid, 1).riderControl);
	assert(Panic(brave, std::numeric_limits<float>::quiet_NaN()).seconds == 0);
	assert(Care(horse, false));
	assert(horse.bond == 100 && !Care(horse, true));
	Tick(horse, 1000, false);
	assert(horse.bond == 100 && horse.careCooldownMS == kCareCooldownMS - 1000);
	Tick(horse, 299000, true);
	assert(horse.bond == 399 && Care(horse, true) && horse.bond == 549);
	horse.bond = kMaximumBond - 1;
	horse.careCooldownMS = 0;
	assert(Care(horse, false) && horse.bond == kMaximumBond && !Care(horse, false));
	State sprintHorse = { 5,2,2 }, enduranceHorse = { 2,5,2 };
	assert(Speed(sprintHorse) > Speed(enduranceHorse));
	HorseStamina::Params sp, ep;
	sp.drainLow *= Drain(sprintHorse); sp.drainHigh *= Drain(sprintHorse);
	ep.drainLow *= Drain(enduranceHorse); ep.drainHigh *= Drain(enduranceHorse);
	HorseStamina::State ss, es;
	HorseStamina::Begin(ss,100,100); HorseStamina::Begin(es,100,100);
	HorseStamina::Input in;
	in.maximum=100;in.speed=700;in.normalTop=220;in.sprintTop=700;
	in.forward=1;in.dt=.1f;in.grounded=true;in.sprintRequested=true;
	for (unsigned i=0;i<100;i++) {
		in.current=ss.current;HorseStamina::Step(ss,sp,in);
		in.current=es.current;HorseStamina::Step(es,ep,in);
	}
	assert(es.current > ss.current + 20);
	std::puts("horse experience contracts passed");
}
