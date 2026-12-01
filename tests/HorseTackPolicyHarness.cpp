#include "../drivables/HorseTackPolicy.h"

#include <cstdint>
#include <cstdio>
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

int main()
{
	HorseTackPolicy::State state;
	Check(state.Visible(0x100, true) && state.Size() == 0,
		"tack is visible by default");
	Check(!state.Visible(0x100, false) && state.Size() == 0,
		"wild tack is hidden by default");
	Check(!HorseTackPolicy::RootPublished(0x2000, 0)
		&& !HorseTackPolicy::RootPublished(0x2000, 0x1000),
		"old or absent 3d cannot receive a deferred write");
	Check(HorseTackPolicy::RootPublished(0x2000, 0x2000),
		"the exact newly published root can receive the write");
	Check(state.SetTack(0x100, false, true) && !state.Visible(0x100, true),
		"hide inserts a per-reference exception");
	Check(!state.SetTack(0x100, false, true) && state.Size() == 1,
		"repeated hide is idempotent");
	state.SetTack(0x200, false, true);
	Check(!state.Visible(0x100, true) && !state.Visible(0x200, true)
		&& state.Size() == 2,
		"two horses sharing a base stay independent");
	Check(state.SetTack(0x100, true, true) && state.Visible(0x100, true)
		&& !state.Visible(0x200, true), "show removes only the selected exception");
	Check(state.SetTack(0x300, true, false) && state.Visible(0x300, false),
		"saddling a wild horse creates a visible exception");
	Check(!state.SetTack(0x300, true, false) && state.Size() == 2,
		"a repeated wild saddle is idempotent");
	Check(state.SetTack(0x300, false, false) && !state.Visible(0x300, false)
		&& !state.HasOverride(0x300),
		"removing wild tack returns to the hidden default");
	Check(state.Import(0x400, true) && state.Visible(0x400, false),
		"a saved visible override survives a wild default");
	Check(state.Forget(0x400) && !state.Visible(0x400, false),
		"forgetting a horse restores its base default");
	Check(HorseTackPolicy::RecordShapeValid(1, 12, 2, 4096)
		&& HorseTackPolicy::RecordShapeValid(2, 14, 2, 4096),
		"legacy and current record layouts accept complete entries");
	Check(!HorseTackPolicy::RecordShapeValid(3, 14, 2, 4096)
		&& !HorseTackPolicy::RecordShapeValid(2, 13, 2, 4096)
		&& !HorseTackPolicy::RecordShapeValid(2, 15, 2, 4096)
		&& !HorseTackPolicy::RecordShapeValid(2, 14, 4097, 4096),
		"record validation rejects versions, truncation, trailing data and excess counts");
	Check(HorseTackPolicy::SerializedVisibilityValid(1, 255)
		&& HorseTackPolicy::SerializedVisibilityValid(2, 1)
		&& !HorseTackPolicy::SerializedVisibilityValid(2, 2),
		"version two visibility bytes are strictly boolean");
	HorseTackPolicy::State wireState;
	wireState.Import(0x01000600, false);
	wireState.Import(0x01000601, true);
	FakeWriter wire;
	HorseTackPolicy::WriteRecordBody(wire, wireState);
	const std::vector<std::uint8_t> expectedWire = {
		2, 0, 0, 0,
		0, 6, 0, 1, 0,
		1, 6, 0, 1, 1,
	};
	Check(wire.bytes == expectedWire,
		"version two writes count, ref id and visibility in the DRVT layout");
	FakeReader wireReader = { wire.bytes };
	HorseTackPolicy::LoadState wireLoad;
	wireLoad.BeginAttempt();
	wireLoad.CallbackStarted();
	HorseTackPolicy::State roundTrip;
	std::vector<std::uint32_t> remembered;
	auto wireResult = HorseTackPolicy::ReadRecordBody(wireReader, wireLoad,
		roundTrip, 2, static_cast<std::uint32_t>(wire.bytes.size()), 4096,
		[&](std::uint32_t refID) { remembered.push_back(refID); });
	bool importedVisible = true;
	bool importedHidden = true;
	Check(wireResult.status == HorseTackPolicy::kRecordLoaded
		&& wireResult.loaded == 2 && wireResult.count == 2
		&& roundTrip.OverrideVisible(0x02000600, importedHidden) && !importedHidden
		&& roundTrip.OverrideVisible(0x02000601, importedVisible) && importedVisible
		&& remembered.size() == 2,
		"version two round trips hidden and visible overrides through ref resolution");
	FakeReader duplicateReader = { wire.bytes };
	auto duplicate = HorseTackPolicy::ReadRecordBody(duplicateReader, wireLoad,
		roundTrip, 2, static_cast<std::uint32_t>(wire.bytes.size()), 4096,
		[](std::uint32_t) {});
	Check(duplicate.status == HorseTackPolicy::kRecordDuplicate
		&& duplicateReader.cursor == 0 && roundTrip.Size() == 2,
		"only the first DRVT record is consumed in a load callback");
	FakeWriter legacyWire;
	legacyWire.Write32(2);
	legacyWire.Write32(0x01000500);
	legacyWire.Write32(0x01000501);
	FakeReader legacyReader = { legacyWire.bytes, 0, 0x01000501 };
	HorseTackPolicy::LoadState legacyLoad;
	legacyLoad.CallbackStarted();
	HorseTackPolicy::State legacy;
	auto legacyResult = HorseTackPolicy::ReadRecordBody(legacyReader, legacyLoad,
		legacy, 1, static_cast<std::uint32_t>(legacyWire.bytes.size()), 4096,
		[](std::uint32_t) {});
	Check(legacyResult.status == HorseTackPolicy::kRecordLoaded
		&& legacyResult.loaded == 1 && legacyResult.count == 2
		&& !legacy.Visible(0x02000500, true)
		&& !legacy.HasOverride(0x02000501),
		"version one migrates hidden rows and drops unresolved references");
	FakeWriter badFlagWire;
	badFlagWire.Write32(1);
	badFlagWire.Write32(0x01000700);
	badFlagWire.Write8(2);
	FakeReader badFlagReader = { badFlagWire.bytes };
	HorseTackPolicy::LoadState badFlagLoad;
	badFlagLoad.CallbackStarted();
	HorseTackPolicy::State badFlagState;
	auto badFlag = HorseTackPolicy::ReadRecordBody(badFlagReader, badFlagLoad,
		badFlagState, 2, static_cast<std::uint32_t>(badFlagWire.bytes.size()), 4096,
		[](std::uint32_t) {});
	Check(badFlag.status == HorseTackPolicy::kRecordLoaded
		&& badFlag.loaded == 0 && badFlagState.Size() == 0
		&& badFlagReader.cursor == badFlagWire.bytes.size(),
		"invalid version two visibility is consumed but not imported");
	for (std::uint32_t badLength : { 8u, 10u }) {
		FakeReader malformedReader = { badFlagWire.bytes };
		HorseTackPolicy::LoadState malformedLoad;
		malformedLoad.CallbackStarted();
		HorseTackPolicy::State malformedState;
		auto malformed = HorseTackPolicy::ReadRecordBody(malformedReader,
			malformedLoad, malformedState, 2, badLength, 4096,
			[](std::uint32_t) {});
		Check(malformed.status == HorseTackPolicy::kRecordMalformed
			&& malformedReader.cursor == 4 && malformedState.Size() == 0,
			badLength == 8 ? "truncated DRVT body is rejected before row reads"
				: "DRVT body with trailing data is rejected before row reads");
	}
	FakeWriter capWire;
	capWire.Write32(4097);
	FakeReader capReader = { capWire.bytes };
	HorseTackPolicy::LoadState capLoad;
	capLoad.CallbackStarted();
	HorseTackPolicy::State capState;
	auto capped = HorseTackPolicy::ReadRecordBody(capReader, capLoad, capState,
		2, 4 + 4097 * 5, 4096, [](std::uint32_t) {});
	Check(capped.status == HorseTackPolicy::kRecordMalformed
		&& capReader.cursor == 4 && capState.Size() == 0,
		"record count above the persistent cap is rejected before row reads");
	FakeReader unsupportedReader = { wire.bytes };
	HorseTackPolicy::LoadState unsupportedLoad;
	unsupportedLoad.CallbackStarted();
	HorseTackPolicy::State unsupportedState;
	auto unsupported = HorseTackPolicy::ReadRecordBody(unsupportedReader,
		unsupportedLoad, unsupportedState, 3,
		static_cast<std::uint32_t>(wire.bytes.size()), 4096,
		[](std::uint32_t) {});
	FakeReader afterUnsupportedReader = { wire.bytes };
	auto afterUnsupported = HorseTackPolicy::ReadRecordBody(afterUnsupportedReader,
		unsupportedLoad, unsupportedState, 2,
		static_cast<std::uint32_t>(wire.bytes.size()), 4096,
		[](std::uint32_t) {});
	Check(unsupported.status == HorseTackPolicy::kRecordUnsupported
		&& unsupportedReader.cursor == 0
		&& afterUnsupported.status == HorseTackPolicy::kRecordDuplicate,
		"an unsupported first DRVT record blocks record smuggling behind it");
	HorseTackPolicy::LoadState load;
	load.BeginAttempt();
	Check(load.Finish(true) == HorseTackPolicy::kLoadFinishClear,
		"a successful load without a cosave clears prior overrides");
	load.BeginAttempt();
	load.CallbackStarted();
	Check(load.SyntheticNewGame()
		&& load.Finish(true) == HorseTackPolicy::kLoadFinishClear,
		"synthetic new game preserves the load attempt and selects no-cosave cleanup");
	Check(!load.SyntheticNewGame(),
		"a genuine new game has no load attempt to preserve");
	load.BeginAttempt();
	load.CallbackStarted();
	Check(load.ClaimRecord() && !load.ClaimRecord(),
		"only one tack record is admitted per load callback");
	Check(load.Finish(true) == HorseTackPolicy::kLoadFinishKeep,
		"a successful cosave load keeps imported overrides");
	load.BeginAttempt();
	load.CallbackStarted();
	Check(load.Finish(false) == HorseTackPolicy::kLoadFinishRestore,
		"a failed load restores the previous world's overrides");
	Check(load.Finish(true) == HorseTackPolicy::kLoadFinishNone,
		"an unmatched post-load does not alter appearance state");
	Check(!state.SetTack(0, false, true) && state.Size() == 1,
		"zero reference ids are rejected");
	state.Clear();
	Check(state.Size() == 0 && state.Visible(0x200, true)
		&& !state.Visible(0x300, false),
		"clearing state restores the default policy");
	return failures ? 1 : 0;
}
