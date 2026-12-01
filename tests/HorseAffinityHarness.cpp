#include "../drivables/HorseOwnershipPolicy.h"
#include "../drivables/HorseAffinityTravel.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <limits>

using namespace HorseAffinityPolicy;
static unsigned checks = 0;
static void CheckAt(bool value, int line) { ++checks; if (!value) std::fprintf(stderr, "affinity check failed at line %d\n", line); assert(value); }
#define Check(value) CheckAt(value, __LINE__)
struct Wire {
	std::vector<std::uint8_t> bytes;
	std::size_t cursor = 0;
	void Write8(std::uint8_t value) { bytes.push_back(value); }
	void Write32(std::uint32_t value) { for (unsigned i = 0; i < 4; ++i) Write8(value >> (i * 8)); }
	std::uint8_t Read8() { assert(cursor < bytes.size()); return bytes[cursor++]; }
	std::uint32_t Read32() { std::uint32_t v = 0; for (unsigned i = 0; i < 4; ++i) v |= std::uint32_t(Read8()) << (i * 8); return v; }
	bool ResolveRefID(std::uint32_t id, std::uint32_t& result) { result = id + 0x01000000; return id != 0; }
};
static void Set32(Wire& wire, unsigned offset, std::uint32_t value)
{
	for (unsigned i = 0; i < 4; ++i) wire.bytes.at(offset + i) = value >> (8 * i);
}
static HorseOwnershipPolicy::RecordLoadResult Load(Wire& wire, HorseOwnershipPolicy::State& state,
	unsigned version = 6, unsigned length = 0)
{
	HorseOwnershipPolicy::LoadState load;
	load.CallbackStarted(); wire.cursor = 0;
	return HorseOwnershipPolicy::ReadRecordBody(wire, load, state, version, length ? length : wire.bytes.size(), 4096);
}
int main()
{
	auto horse = HorseExperiencePolicy::Generate(0x01001234);
	horse.bond = 6123; horse.rideMS = 789; horse.careCooldownMS = 150123;
	auto state = Migrate(horse, 50 * kSecond, 0x01001234);
	Check(horse.bond == 6123 && !horse.rideMS && !horse.careCooldownMS);
	Check(state.stage == Trusted && state.announced == Trusted && state.progress == 789000);
	Check(state.rewardAt == 200123000 && Valid(horse, state, 50 * kSecond));
	Check(!Add(horse, state, 211000).milestone && horse.bond == 6124 && !state.progress);
	Check(CommitCare(horse, state, state.rewardAt - 1, Care::Feed, true, true).after == 6124);
	Check(CommitCare(horse, state, state.rewardAt, Care::Feed, true, false).after == 6124);
	Check(CommitCare(horse, state, state.rewardAt, Care::Pat, false, false).after == 6124);
	Check(CommitCare(horse, state, state.rewardAt, Care::Feed, true, true).after == 6274);
	Check(CommitCare(horse, state, state.rewardAt - 1, Care::Pat, true, false).after == 6274);
	Check(CommitCare(horse, state, state.rewardAt, Care::Brush, true, false).after == 6274);
	Check(CommitCare(horse, state, state.rewardAt, Care::Brush, false, true).after == 6274);
	Check(CommitCare(horse, state, state.rewardAt, static_cast<Care>(255), true, true).after == 6274);
	Check(CommitCare(horse, state, state.rewardAt, Care::Brush, true, true).after == 6374);
	Check(CommitCare(horse, state, state.rewardAt - 1, Care::Feed, true, true).after == 6374);
	for (unsigned bond : { 0u, 799u, 800u, 999u, 1000u, 4799u, 4800u, 4999u, 5000u, 7799u, 7800u, 7999u, 8000u, 10000u }) {
		horse.bond = bond; state = Migrate(horse, 0, 1);
		Check(Valid(horse, state, 0) && !Finish(horse, state, bond).milestone);
	}
	horse.bond = 999; state = Migrate(horse, 0, 1);
	Check(Add(horse, state, kPoint).milestone && state.stage == Familiar);
	horse.bond = 800; Check(!Finish(horse, state, 1000).milestone && state.stage == Familiar);
	horse.bond = 799; Check(!Finish(horse, state, 800).milestone && state.stage == Unfamiliar);
	Check(!Add(horse, state, 201 * Clock(kPoint)).milestone && state.stage == Familiar);
	horse.bond = 9999; state = Migrate(horse, 0, 1);
	Check(Add(horse, state, 900000000000ull).after == 10000 && !state.progress);
	Check(!CommitCare(horse, state, 0, Care::Pat, true, false).milestone && state.rewardAt == 0);

	HorseAffinityTravel::Sample sample { 1, 2, 3, 0, 0, 91.875f, 91.875f, 800, true, true, false };
	for (auto elapsed : { 10000ull, 16667ull, 250000ull, 1000000ull }) {
		HorseAffinityTravel::State travel;
		auto local = sample;
		Check(!HorseAffinityTravel::Observe(travel, local, elapsed));
		Clock credit = 0;
		for (unsigned i = 0; i < 60000000 / elapsed; ++i) {
			local.x += 91.875 * double(elapsed) / kSecond;
			credit += HorseAffinityTravel::Observe(travel, local, elapsed);
		}
		Check(credit == elapsed * (60000000 / elapsed));
	}
	for (float walk : { 10.f, 30.f, 60.f, 91.875f }) {
		HorseAffinityTravel::State travel;
		auto local = sample; local.walkCap = local.speed = walk;
		HorseAffinityTravel::Observe(travel, local, 250000);
		local.x += walk * .25;
		Check(HorseAffinityTravel::Observe(travel, local, 250000) == 250000);
		Check(HorseAffinityTravel::Observe(travel, local, 250000) == 0);
		local.x += (std::min)(30.f, .5f * walk) * .125;
		Check(HorseAffinityTravel::Observe(travel, local, 250000) == 125000);
	}
	for (unsigned fault = 0; fault < 10; ++fault) {
		HorseAffinityTravel::State travel; auto local = sample;
		HorseAffinityTravel::Observe(travel, local, 250000); local.x = 25;
		if (fault == 0) local.horse++;
		if (fault == 1) local.cell++;
		if (fault == 2) local.root++;
		if (fault == 3) local.safe = false;
		if (fault == 4) local.intent = false;
		if (fault == 5) local.discontinuity = true;
		if (fault == 6) local.walkCap = 0;
		if (fault == 7) local.walkCap = std::numeric_limits<float>::quiet_NaN();
		if (fault == 8) local.x = 1000;
		Check(!HorseAffinityTravel::Observe(travel, local, fault == 9 ? 1000001 : 250000));
	}
	HorseAffinityTravel::State circle;
	Clock circular = 0;
	for (unsigned i = 0; i <= 240; ++i) {
		auto local = sample; local.x = 100 * std::cos(i * .2); local.y = 100 * std::sin(i * .2);
		circular += HorseAffinityTravel::Observe(circle, local, 250000);
	}
	Check(circular == 60 * kSecond);

	horse.bond = 5100; state = Migrate(horse, 0, 1);
	Check(Incident(horse, state, 0, Source::Unknown, true, false).after == 5100);
	Check(Incident(horse, state, 0, Source::Player, false, false).after == 5100);
	Check(Incident(horse, state, 0, Source::Player, true, true).after == 5100);
	Check(Incident(horse, state, 0, Source::Player, true, false).after == 5100 && state.waryUntil == 60 * kSecond);
	for (Clock now = 1; now < kSecond; now += 10000) Check(Incident(horse, state, now, Source::Player, true, false).after == 5100);
	Check(Incident(horse, state, kSecond, Source::Player, true, false).after == 5000);
	Check(Incident(horse, state, 2 * kSecond, Source::Player, true, false).after == 4800 && state.stage == Trusted);
	Check(Incident(horse, state, 3 * kSecond, Source::Player, true, false).after == 4800);
	Check(CommitCare(horse, state, 4 * kSecond, Care::Feed, true, true).after == 4800);
	Check(Incident(horse, state, 30 * kSecond, Source::Player, true, false).after == 4800 && state.incidents == 1);
	Check(Valid(horse, state, 30 * kSecond));
	Episode episode;
	Threat(episode, state, Source::Unknown, true, 1, true); Check(!episode.active);
	Threat(episode, state, Source::ExternalHostile, true, .5f, false); Check(episode.active);
	for (unsigned i = 0; i < 19; ++i) Check(!ResolveEpisode(episode, state, kSecond, true, false, true, .1f, false));
	Check(ResolveEpisode(episode, state, kSecond, true, false, true, .1f, false));
	Check(!ResolveEpisode(episode, state, kSecond, true, false, true, .1f, true));
	Threat(episode, state, Source::ExternalHostile, true, 1, true);
	Threat(episode, state, Source::Player, true, 1, true);
	for (unsigned i = 0; i < 121; ++i) Check(!ResolveEpisode(episode, state, kSecond, true, false, true, .1f, true));
	Check(state.encounterConsumed && !episode.active);
	Threat(episode, state, Source::ExternalHostile, true, 1, true);
	Check(!ResolveEpisode(episode, state, kSecond, false, false, true, .1f, true) && !episode.active);

	HorseOwnershipPolicy::State saved;
	saved.RegisterStable(1, 0, HorseOwnershipPolicy::kOwned);
	saved.RegisterStable(2, 0, HorseOwnershipPolicy::kOwned);
	saved.SetClock(50 * kSecond);
	horse.bond = 6321; horse.careCooldownMS = 150123; horse.rideMS = 789;
	saved.SetExperience(1, horse);
	Wire wire; HorseOwnershipPolicy::WriteRecordBody(wire, saved);
	Check(wire.bytes.size() == 264 && HorseOwnershipPolicy::RecordShapeValid(6, 264, 2, 4096));
	Check(!HorseOwnershipPolicy::RecordShapeValid(6, 264, 4097, 4096));
	HorseOwnershipPolicy::State loaded;
	Check(Load(wire, loaded).loaded == 2 && loaded.Clock() == 50 * kSecond);
	auto* row = loaded.Find(0x01000001);
	Check(row && row->experience.bond == 6321 && !row->experience.careCooldownMS && !row->experience.rideMS);
	Check(row->affinity.progress == 789000 && row->affinity.rewardAt == 200123000 && row->affinity.announced == Trusted);
	for (unsigned bytes = 1; bytes < wire.bytes.size(); ++bytes) {
		Wire shortWire = wire; shortWire.bytes.resize(bytes); HorseOwnershipPolicy::State empty;
		Check(Load(shortWire, empty).status == HorseOwnershipPolicy::kRecordMalformed && empty.Size() == 0);
	}
	Wire extra = wire; extra.Write8(0); HorseOwnershipPolicy::State empty;
	Check(Load(extra, empty).status == HorseOwnershipPolicy::kRecordMalformed);
	for (unsigned offset : { 43u, 44u, 45u, 49u, 50u, 54u, 61u, 69u, 77u, 85u, 93u, 101u, 109u, 117u, 118u, 119u, 120u, 121u }) {
		Wire bad = wire; bad.bytes.at(offset + 20) = 255; HorseOwnershipPolicy::State partial;
		Check(Load(bad, partial).loaded == 1 && !partial.Find(0x01000001) && partial.Find(0x01000002));
	}
	Wire duplicate = wire; Set32(duplicate, 20 + 122, 1); HorseOwnershipPolicy::State unique;
	Check(Load(duplicate, unique).loaded == 1);
	Wire badCount = wire; Set32(badCount, 8, 4097); HorseOwnershipPolicy::State none;
	Check(Load(badCount, none).status == HorseOwnershipPolicy::kRecordMalformed);
	Wire badClock = wire; Set32(badClock, 12, 0xFFFFFFFF); Set32(badClock, 16, 0xFFFFFFFF);
	Check(Load(badClock, none).status == HorseOwnershipPolicy::kRecordMalformed);
	loaded.AdvanceClock(151 * kSecond);
	Check(loaded.Care(0x01000001, Care::Pat, true, false, 1000).after == 6421);
	Check(loaded.Care(0x01000001, Care::Feed, true, true, 1000).after == 6421);
	Check(loaded.Care(0x01000002, Care::Feed, true, true, 1000).after == 150);
	Wire after; HorseOwnershipPolicy::WriteRecordBody(after, loaded);
	HorseOwnershipPolicy::State again; Check(Load(after, again).loaded == 2);
	Check(again.Care(0x02000001, Care::Pat, true, false, 1000).after == 6421);
	auto backup = again;
	again.Clear(); again = backup;
	Check(again.Clock() == backup.Clock() && again.Find(0x02000001)->affinity.rewardAt == backup.Find(0x02000001)->affinity.rewardAt);
	again.Clear(); Check(!again.Clock() && !again.Size());
	std::printf("horse affinity: %u checks passed\n", checks);
}
