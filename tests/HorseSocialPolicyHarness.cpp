#include "../drivables/HorseSocialPolicy.h"
#include "../drivables/HorseOwnershipPolicy.h"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace HorseSocialPolicy;
unsigned checks = 0;
void Check(bool value) { ++checks; assert(value); }
struct Wire {
	std::vector<std::uint8_t> bytes;
	std::size_t cursor = 0;
	void Write8(std::uint8_t v) { bytes.push_back(v); }
	void Write32(std::uint32_t v) { for (unsigned i=0;i<4;++i) Write8(v>>(i*8)); }
	std::uint8_t Read8() { return bytes.at(cursor++); }
	std::uint32_t Read32() { std::uint32_t v=0; for (unsigned i=0;i<4;++i) v|=std::uint32_t(Read8())<<(i*8); return v; }
	bool ResolveRefID(std::uint32_t id,std::uint32_t& out) { out=id+10; return true; }
};
Cue Wait(State& state, float seconds, Sample sample, float dt = .25f)
{
	Cue result = Cue::None;
	for (unsigned i = 0; i < unsigned(seconds / dt + .5f); ++i) {
		auto cue = Step(state, dt, sample);
		if (cue != Cue::None) { Check(result == Cue::None); result = cue; }
	}
	return result;
}
int main()
{
	for (float dt : { 1.f/30, 1.f/60, 1.f/144, .1f, .25f }) {
		State state;
		Sample sample; sample.distance = 200; sample.eligible = true; sample.bond = .63f;
		Check(Wait(state, 2, sample, dt) == Cue::None);
		sample.distance = 600;
		Check(Wait(state, 11, sample, dt) == Cue::None);
		sample.distance = 200;
		Check(Wait(state, 1, sample, dt) == Cue::Attend);
		Check(Wait(state, 30, sample, dt) == Cue::None);
		sample.distance = 600; Wait(state, 9, sample, dt); sample.distance = 200;
		Check(Wait(state, 1, sample, dt) == Cue::None);
		sample.distance = 1300; Wait(state, 31, sample, dt); sample.distance = 300;
		Check(Wait(state, 1, sample, dt) == Cue::Return);
		sample.distance = 200;
		Check(Wait(state, 5, sample, dt) == Cue::None);
		sample.distance = 1300; Wait(state, 31, sample, dt); sample.distance = 200;
		Check(Wait(state, 2, sample, dt) == Cue::None);
	}
	for (unsigned fault = 0; fault < 6; ++fault) {
		State state; Sample sample; sample.distance = 200; sample.bond = .8f; sample.eligible = true;
		Wait(state, 1, sample); sample.distance = 1500; Wait(state, 31, sample); sample.distance = 200;
		if (fault == 0) sample.eligible = false;
		if (fault == 1) sample.bond = .2499f;
		if (fault == 2) sample.riding = true;
		if (fault == 3) sample.greetings = false;
		if (fault == 4) SuppressArrival(state);
		if (fault == 5) state = {};
		Check(Wait(state, 1, sample) == Cue::None);
		sample.eligible = sample.greetings = true; sample.riding = false; sample.bond = .8f;
		Check(Wait(state, 5, sample) == Cue::None);
	}
	State state; Sample sample; sample.distance = 600; sample.eligible = true;
	Wait(state, 11, sample); sample.distance = 200; sample.eligible = false;
	Wait(state, 3, sample); sample.eligible = true;
	Check(Wait(state, 2, sample) == Cue::None);
	Check(Step(state, NAN, sample) == Cue::None && Step(state, -1, sample) == Cue::None);
	HorseOwnershipPolicy::State saved;
	saved.RegisterStable(1, 0, HorseOwnershipPolicy::kOwned);
	saved.RegisterStable(2, 0, HorseOwnershipPolicy::kOwned);
	using namespace HorseAffinityPolicy;
	Check(saved.ReserveSocial(1, 30*kSecond));
	Check(!saved.ReserveSocial(1, 180*kSecond));
	Check(saved.ReserveSocial(2, 180*kSecond));
	saved.AdvanceClock(30*kSecond);
	Check(saved.ReserveSocial(1, 180*kSecond));
	Check(!saved.ReserveSocial(2, 30*kSecond));
	Check(saved.Find(1)->experience.bond == 0 && saved.Find(2)->experience.bond == 0);
	Check(!saved.ReserveSocial(99, kSecond) && !saved.ReserveSocial(1, 301*kSecond));
	Wire wire;
	HorseOwnershipPolicy::WriteRecordBody(wire,saved);
	HorseOwnershipPolicy::State loaded;
	HorseOwnershipPolicy::LoadState load; load.CallbackStarted();
	auto result=HorseOwnershipPolicy::ReadRecordBody(wire,load,loaded,6,wire.bytes.size(),4096);
	Check(result.status==HorseOwnershipPolicy::kRecordLoaded && result.loaded==2);
	Check(loaded.Clock()==30*kSecond && loaded.Find(11)->affinity.socialAt==210*kSecond);
	Check(loaded.Find(12)->affinity.socialAt==180*kSecond);
	Check(!loaded.ReserveSocial(11,kSecond) && !loaded.ReserveSocial(12,kSecond));
	loaded.AdvanceClock(150*kSecond);
	Check(loaded.ReserveSocial(12,30*kSecond) && !loaded.ReserveSocial(11,kSecond));
	Check(!loaded.Find(11)->experience.bond && !loaded.Find(12)->experience.bond);
	std::printf("horse social policy: %u checks passed\n", checks);
}
