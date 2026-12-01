#include "../drivables/HorseOwnershipPolicy.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

static int failures = 0;

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

struct FakeWriter
{
	std::vector<std::uint8_t> bytes;

	void Write32(std::uint32_t value)
	{
		for (unsigned i = 0; i < 4; i++)
			bytes.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
	}

	void Write8(std::uint8_t value) { bytes.push_back(value); }
};

struct FakeReader
{
	const std::vector<std::uint8_t>& bytes;
	std::size_t cursor = 0;
	std::uint32_t rejected = 0;

	std::uint32_t Read32()
	{
		std::uint32_t value = 0;
		for (unsigned i = 0; i < 4; i++)
			value |= static_cast<std::uint32_t>(bytes[cursor++]) << (i * 8);
		return value;
	}

	std::uint8_t Read8() { return bytes[cursor++]; }

	bool ResolveRefID(std::uint32_t refID, std::uint32_t& resolved)
	{
		if (refID == rejected) return false;
		resolved = refID + 0x01000000;
		return true;
	}
};

static void WriteLegacyRecordBody(FakeWriter& writer, const HorseOwnershipPolicy::State& state)
{
	writer.Write32(state.LastRidden()); writer.Write32(state.ActiveHorse());
	writer.Write32(static_cast<std::uint32_t>(state.Size()));
	for (const auto& row : state.Horses()) {
		writer.Write32(row.first); writer.Write32(row.second.originalOwnerID);
		writer.Write8(row.second.possession);
		for (auto ch : row.second.customName) writer.Write8(ch);
		writer.Write8(row.second.stabled); writer.Write8(row.second.command);
		auto horse = row.second.experience;
		writer.Write8(horse.speed); writer.Write8(horse.endurance); writer.Write8(horse.nerve);
		writer.Write32(horse.bond);
		writer.Write32(row.second.affinity.rewardAt / 1000);
		writer.Write32(row.second.affinity.progress / 1000);
	}
}

int main()
{
	using namespace HorseOwnershipPolicy;
	State state;
	Check(state.Classify(0x100, 0, false) == kClaim,
		"an unowned horse is claimable");
	Check(state.Classify(0x100, 0x200, true) == kRide,
		"native npc or faction permission rides without theft");
	Check(state.Classify(0x100, 0x200, false) == kSteal,
		"a foreign owner requires theft");
	Check(state.RecordMount(0x100, 0, kOwned)
		&& !state.IsStolen(0x100) && state.LastRidden() == 0x100,
		"mounting an unowned horse records player ownership");
	Check(!state.IsStabled(0x100) && state.ActiveHorse() == 0,
		"riding alone does not register or activate a horse");
	Check(state.Classify(0x100, 0x200, false) == kRide,
		"a recorded horse rides without another ownership prompt");
	Check(state.RecordMount(0x200, 0x300, kStolen)
		&& state.IsStolen(0x200) && state.LastRidden() == 0x200,
		"mounting a foreign horse records theft and last ridden state");
	const Entry* stolen = state.Find(0x200);
	Check(stolen && stolen->originalOwnerID == 0x300,
		"the original npc or faction owner is retained");
	Check(!state.RecordMount(0x200, 0x400, kStolen)
		&& state.Find(0x200)->originalOwnerID == 0x300,
		"repeat rides do not replace the original owner");
	Check(state.RegisterStable(0x100, 0, kOwned)
		&& state.IsStabled(0x100) && state.ActiveHorse() == 0x100,
		"the first explicit stable registration becomes active");
	Check(state.RegisterStable(0x200, 0x300, kStolen)
		&& state.StableSize() == 2 && state.ActiveHorse() == 0x100,
		"later registrations do not silently replace the active horse");
	Check(state.SetActiveHorse(0x200) && state.ActiveHorse() == 0x200
		&& !state.SetActiveHorse(0x300),
		"only a registered horse can become active");
	Check(state.SetCommand(0x100, kCommandFollow)
		&& state.FollowingHorse() == 0x100
		&& state.GetCommand(0x100) == kCommandFollow,
		"a registered horse can be told to follow");
	Check(state.SetCommand(0x200, kCommandFollow)
		&& state.FollowingHorse() == 0x200
		&& state.GetCommand(0x100) == kCommandWait,
		"a new follower leaves the previous horse waiting");
	Check(state.RemoveStable(0x200) && !state.IsStabled(0x200)
		&& state.ActiveHorse() == 0x100 && state.FollowingHorse() == 0,
		"removing the active follower promotes the stable and clears follow state");
	Check(!state.SetCommand(0x200, kCommandWait)
		&& !state.SetCommand(0x300, kCommandFollow),
		"unstabled and unknown horses reject commands");
	Check(state.SetCustomName(0x100, "  Old Tom  ")
		&& !std::strcmp(state.CustomName(0x100), "Old Tom"),
		"an owned horse accepts a trimmed individual name");
	Check(!state.SetCustomName(0x200, "Bandit") && !state.CustomName(0x200),
		"a stolen horse cannot be named");
	Check(!state.SetCustomName(0x100, "Bad/Name")
		&& !std::strcmp(state.CustomName(0x100), "Old Tom"),
		"invalid punctuation cannot corrupt an existing horse name");
	Check(state.SetCustomName(0x100, "") && !state.CustomName(0x100),
		"an empty name restores the base horse name");
	Check(!state.AwaitsName(0x100), "an unfamiliar horse does not ask for a name");
	Check(state.SetBondForDebug(0x100, 10) && state.AwaitsName(0x100),
		"a familiar owned horse on its base name asks for one");
	Check(state.SetCustomName(0x100, "Old Tom") && !state.AwaitsName(0x100)
			&& state.SetCustomName(0x100, "") && state.AwaitsName(0x100),
		"a named horse stops asking until its base name returns");
	State thief;
	thief.RegisterStable(0x500, 0x300, kStolen);
	Check(thief.SetBondForDebug(0x500, 60) && !thief.AwaitsName(0x500),
		"a stolen horse never asks for a name");
	state.ClearLastIf(0x200);
	Check(state.LastRidden() == 0 && state.IsStolen(0x200),
		"death clears last ridden without forgiving theft");
	state.SetLastRidden(0x100);
	Check(state.Forget(0x100) && state.LastRidden() == 0 && state.Size() == 1,
		"forget removes one reference and its last ridden pointer");
	State forgottenActive;
	forgottenActive.RegisterStable(0x400, 0, kOwned);
	forgottenActive.RegisterStable(0x401, 0, kOwned);
	Check(forgottenActive.Forget(0x400)
		&& forgottenActive.ActiveHorse() == 0x401,
		"forgetting the active reference promotes a remaining stable horse");
	Check(RecordShapeValid(1, 26, 2, 4096)
		&& RecordShapeValid(2, 90, 2, 4096)
		&& RecordShapeValid(3, 96, 2, 4096)
		&& RecordShapeValid(4, 98, 2, 4096)
		&& !RecordShapeValid(2, 89, 2, 4096)
		&& !RecordShapeValid(3, 95, 2, 4096)
		&& !RecordShapeValid(4, 97, 2, 4096)
		&& !RecordShapeValid(5, 98, 2, 4096)
		&& !RecordShapeValid(1, 25, 2, 4096)
		&& !RecordShapeValid(1, 26, 4097, 4096),
		"ownership records require an exact bounded versioned shape");
	Check(SerializedPossessionValid(kOwned) && SerializedPossessionValid(kStolen)
		&& !SerializedPossessionValid(0) && !SerializedPossessionValid(3),
		"only owned and stolen possession bytes are valid");
	Check(SerializedCommandValid(kCommandFree)
		&& SerializedCommandValid(kCommandFollow)
		&& SerializedCommandValid(kCommandWait)
		&& !SerializedCommandValid(3),
		"only free, follow and wait command bytes are valid");

	State wireState;
	wireState.Import(0x01000600, 0, kOwned, nullptr, true);
	wireState.Import(0x01000601, 0x01000200, kStolen, nullptr, true);
	wireState.SetCustomName(0x01000600, "Lucky");
	wireState.SetLastRidden(0x01000601);
	wireState.SetActiveHorse(0x01000600);
	wireState.SetCommand(0x01000600, kCommandFollow);
	wireState.SetCommand(0x01000601, kCommandWait);
	auto trained = wireState.Find(0x01000600)->experience;
	trained.bond = 4321;
	trained.careCooldownMS = 150123;
	trained.rideMS = 789;
	wireState.SetExperience(0x01000600, trained);
	FakeWriter wire;
	WriteLegacyRecordBody(wire, wireState);
	const std::vector<std::uint8_t> legacy = {
		1, 6, 0, 1, 2, 0, 0, 0,
		0, 6, 0, 1, 0, 0, 0, 0, 1,
		1, 6, 0, 1, 0, 2, 0, 1, 2,
	};
	Check(wire.bytes.size() == 128
		&& !std::strcmp((const char*)&wire.bytes[21], "Lucky")
		&& wire.bytes[53] == 1 && wire.bytes[54] == kCommandFollow
		&& wire.bytes[111] == 1 && wire.bytes[112] == kCommandWait,
		"DRVN version five writes active, stable and command state with bounded names");
	FakeReader reader = { wire.bytes };
	LoadState load;
	load.BeginAttempt();
	load.CallbackStarted();
	State roundTrip;
	auto loaded = ReadRecordBody(reader, load, roundTrip, 5,
		static_cast<std::uint32_t>(wire.bytes.size()), 4096);
	const Entry* loadedStolen = roundTrip.Find(0x02000601);
	Check(loaded.status == kRecordLoaded && loaded.loaded == 2
		&& roundTrip.LastRidden() == 0x02000601
		&& roundTrip.ActiveHorse() == 0x02000600
		&& roundTrip.StableSize() == 2
		&& roundTrip.CustomName(0x02000600)
		&& !std::strcmp(roundTrip.CustomName(0x02000600), "Lucky")
		&& roundTrip.FollowingHorse() == 0x02000600
		&& roundTrip.GetCommand(0x02000601) == kCommandWait
		&& loadedStolen && loadedStolen->originalOwnerID == 0x02000200
		&& loadedStolen->possession == kStolen,
		"ownership, names, stable roster and active horse round trip through form id resolution");
	Check(roundTrip.Find(0x02000600)->experience.bond == 4321
		&& roundTrip.Find(0x02000600)->affinity.rewardAt == 150123000 && !roundTrip.Find(0x02000600)->experience.careCooldownMS
		&& roundTrip.Find(0x02000600)->affinity.progress == 789000 && !roundTrip.Find(0x02000600)->experience.rideMS
		&& roundTrip.Find(0x02000600)->experience.speed == trained.speed,
		"traits, bond and care cooldown survive save and load-order changes");
	std::vector<std::uint8_t> oldFour(wire.bytes.begin(), wire.bytes.begin() + 12);
	for (unsigned offset : {12u, 70u})
		oldFour.insert(oldFour.end(), wire.bytes.begin() + offset, wire.bytes.begin() + offset + 43);
	FakeReader oldFourReader = { oldFour };
	LoadState oldFourLoad;
	oldFourLoad.CallbackStarted();
	State oldFourState;
	auto migratedFour = ReadRecordBody(oldFourReader, oldFourLoad, oldFourState, 4,
		static_cast<std::uint32_t>(oldFour.size()), 4096);
	Check(migratedFour.loaded == 2 && oldFourState.GetCommand(0x02000600) == kCommandFollow
		&& HorseExperiencePolicy::Valid(oldFourState.Find(0x02000600)->experience)
		&& oldFourState.Find(0x02000600)->experience.bond == 0,
		"version four gains traits without losing commands or inventing bond");
	for (unsigned field : { 55u, 56u, 57u, 61u, 65u, 69u }) {
		auto corrupt = wire.bytes;
		corrupt[field] = 255;
		FakeReader corruptReader = { corrupt };
		LoadState corruptLoad;
		corruptLoad.CallbackStarted();
		State corruptState;
		auto result = ReadRecordBody(corruptReader, corruptLoad, corruptState, 5,
			static_cast<std::uint32_t>(corrupt.size()), 4096);
		Check(result.status == kRecordLoaded && result.loaded == 1
			&& !corruptState.Find(0x02000600) && corruptState.Find(0x02000601),
			"an invalid rating, bond or clock discards only its own row");
	}
	FakeReader truncatedReader = { wire.bytes };
	LoadState truncatedLoad;
	truncatedLoad.CallbackStarted();
	State truncatedState;
	auto truncated = ReadRecordBody(truncatedReader, truncatedLoad, truncatedState, 5,
		static_cast<std::uint32_t>(wire.bytes.size() - 1), 4096);
	Check(truncated.status == kRecordMalformed && truncatedReader.cursor == 12,
		"a truncated experience record is rejected before reading its rows");
	FakeReader duplicateReader = { wire.bytes };
	auto duplicate = ReadRecordBody(duplicateReader, load, roundTrip, 5,
		static_cast<std::uint32_t>(wire.bytes.size()), 4096);
	Check(duplicate.status == kRecordDuplicate && duplicateReader.cursor == 0,
		"only the first DRVN record is consumed");

	FakeReader legacyReader = { legacy };
	LoadState legacyLoad;
	legacyLoad.CallbackStarted();
	State legacyState;
	auto legacyLoaded = ReadRecordBody(legacyReader, legacyLoad, legacyState, 1,
		static_cast<std::uint32_t>(legacy.size()), 4096);
	Check(legacyLoaded.status == kRecordLoaded && legacyLoaded.loaded == 2
		&& legacyState.LastRidden() == 0x02000601
		&& legacyState.StableSize() == 2
		&& legacyState.ActiveHorse() == 0x02000601
		&& !legacyState.CustomName(0x02000600),
		"version one ownership migrates into a stable with last ridden active");

	FakeWriter versionTwo;
	versionTwo.Write32(0x01000610);
	versionTwo.Write32(1);
	versionTwo.Write32(0x01000610);
	versionTwo.Write32(0);
	versionTwo.Write8(kOwned);
	const char versionTwoName[kNameCapacity] = "Scout";
	for (std::size_t i = 0; i < kNameCapacity; i++)
		versionTwo.Write8(static_cast<std::uint8_t>(versionTwoName[i]));
	FakeReader versionTwoReader = { versionTwo.bytes };
	LoadState versionTwoLoad;
	versionTwoLoad.CallbackStarted();
	State versionTwoState;
	auto versionTwoLoaded = ReadRecordBody(versionTwoReader, versionTwoLoad,
		versionTwoState, 2, static_cast<std::uint32_t>(versionTwo.bytes.size()), 4096);
	Check(versionTwoLoaded.status == kRecordLoaded && versionTwoLoaded.loaded == 1
		&& versionTwoState.LastRidden() == 0x02000610
		&& versionTwoState.ActiveHorse() == 0x02000610
		&& versionTwoState.IsStabled(0x02000610)
		&& !std::strcmp(versionTwoState.CustomName(0x02000610), "Scout"),
		"version two names migrate with stable and active horse state");

	FakeWriter versionThree;
	versionThree.Write32(0x01000611);
	versionThree.Write32(0x01000611);
	versionThree.Write32(1);
	versionThree.Write32(0x01000611);
	versionThree.Write32(0);
	versionThree.Write8(kOwned);
	for (std::size_t i = 0; i < kNameCapacity; i++) versionThree.Write8(0);
	versionThree.Write8(1);
	FakeReader versionThreeReader = { versionThree.bytes };
	LoadState versionThreeLoad;
	versionThreeLoad.CallbackStarted();
	State versionThreeState;
	auto versionThreeLoaded = ReadRecordBody(versionThreeReader, versionThreeLoad,
		versionThreeState, 3, static_cast<std::uint32_t>(versionThree.bytes.size()), 4096);
	Check(versionThreeLoaded.status == kRecordLoaded && versionThreeLoaded.loaded == 1
		&& versionThreeState.ActiveHorse() == 0x02000611
		&& versionThreeState.IsStabled(0x02000611)
		&& versionThreeState.GetCommand(0x02000611) == kCommandFree,
		"version three stable entries migrate with no standing command");

	FakeWriter badWire;
	badWire.Write32(0x01000602);
	badWire.Write32(1);
	badWire.Write32(0x01000602);
	badWire.Write32(0x01000200);
	badWire.Write8(3);
	FakeReader badReader = { badWire.bytes };
	LoadState badLoad;
	badLoad.CallbackStarted();
	State badState;
	auto bad = ReadRecordBody(badReader, badLoad, badState, 1,
		static_cast<std::uint32_t>(badWire.bytes.size()), 4096);
	Check(bad.status == kRecordLoaded && bad.loaded == 0
		&& badState.Size() == 0 && badState.LastRidden() == 0x02000602,
		"invalid possession rows are discarded independently of last ridden");

	FakeWriter badCommandWire;
	badCommandWire.Write32(0);
	badCommandWire.Write32(0);
	badCommandWire.Write32(1);
	badCommandWire.Write32(0x01000612);
	badCommandWire.Write32(0);
	badCommandWire.Write8(kOwned);
	for (std::size_t i = 0; i < kNameCapacity; i++) badCommandWire.Write8(0);
	badCommandWire.Write8(1);
	badCommandWire.Write8(9);
	FakeReader badCommandReader = { badCommandWire.bytes };
	LoadState badCommandLoad;
	badCommandLoad.CallbackStarted();
	State badCommandState;
	auto badCommand = ReadRecordBody(badCommandReader, badCommandLoad,
		badCommandState, 4,
		static_cast<std::uint32_t>(badCommandWire.bytes.size()), 4096);
	Check(badCommand.status == kRecordLoaded && badCommand.loaded == 0
		&& badCommandState.Size() == 0 && badCommandState.FollowingHorse() == 0,
		"invalid command rows are discarded without creating follow state");

	State permittedState;
	permittedState.SetLastRidden(0x01000603);
	FakeWriter permittedWire;
	WriteLegacyRecordBody(permittedWire, permittedState);
	FakeReader permittedReader = { permittedWire.bytes };
	LoadState permittedLoad;
	permittedLoad.CallbackStarted();
	State permittedRoundTrip;
	auto permitted = ReadRecordBody(permittedReader, permittedLoad,
		permittedRoundTrip, 5,
		static_cast<std::uint32_t>(permittedWire.bytes.size()), 4096);
	Check(permitted.status == kRecordLoaded && permitted.loaded == 0
		&& permittedRoundTrip.Size() == 0
		&& permittedRoundTrip.ActiveHorse() == 0
		&& permittedRoundTrip.LastRidden() == 0x02000603,
		"a faction-permitted last ridden horse needs no ownership row");
	FakeReader shortReader = { badWire.bytes };
	LoadState shortLoad;
	shortLoad.CallbackStarted();
	State shortState;
	auto malformed = ReadRecordBody(shortReader, shortLoad, shortState, 1, 16, 4096);
	Check(malformed.status == kRecordMalformed && shortReader.cursor == 8,
		"a truncated DRVN record is rejected before reading rows");

	State reassigned;
	reassigned.RecordMount(0x01000604, 0x01000200, kStolen);
	Check(reassigned.RecordOwned(0x01000604)
		&& !reassigned.IsStolen(0x01000604)
		&& reassigned.Find(0x01000604)->originalOwnerID == 0,
		"native player ownership promotes a previously stolen horse");

	LoadState lifecycle;
	lifecycle.BeginAttempt();
	lifecycle.CallbackStarted();
	Check(lifecycle.Finish(true) == kLoadFinishKeep,
		"a successful cosave load keeps imported ownership");
	lifecycle.BeginAttempt();
	Check(lifecycle.Finish(true) == kLoadFinishClear,
		"a successful load without a callback clears stale ownership");
	lifecycle.BeginAttempt();
	lifecycle.CallbackStarted();
	Check(lifecycle.Finish(false) == kLoadFinishRestore,
		"a failed load restores the previous world ownership snapshot");
	return failures ? 1 : 0;
}
