#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameExtraData.h"
#include "nvse/PluginAPI.h"
#include "HuntSquads.h"
#include "Encounters.h"
#include "FormSpec.h"
#include "HorseOwnershipPolicy.h"
#include "RideShares.h"
#include "SceneApi.h"
#include "Traffic.h"
#include "Log.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace Drivables::HuntSquads {
	constexpr float kPollSeconds = 1.0f;
	constexpr float kPersistentPollSeconds = 10.0f;
	constexpr UInt32 kRecordVersion = 1;
	constexpr UInt32 kMaxSaved = 1024;

	struct Row {
		std::string questSpec;
		std::vector<std::string> leaderSpecs;
		UInt32 questID = 0;
		std::vector<UInt32> leaders;
		std::vector<unsigned> squad;
	};

	static std::vector<Row> s_rows;
	static bool s_resolved = false;
	static std::unordered_set<UInt32> s_counted;
	static std::vector<UInt32> s_snapshot;
	static float s_poll = 0, s_persistentPoll = 0;
	static const std::vector<unsigned> s_none;

	struct Saved {
		std::unordered_set<UInt32> counted;
		std::vector<std::vector<unsigned>> squads;
	};

	static Saved s_before;
	static HorseOwnershipPolicy::LoadState s_load;

	void ReadSettings(const char* path)
	{
		s_rows.clear();
		s_resolved = false;
		static char section[4096];
		DWORD length = GetPrivateProfileSectionA("HuntSquads", section, sizeof section, path);
		for (const char* line = section; length && *line; line += strlen(line) + 1) {
			std::string text = line;
			size_t equals = text.find('=');
			if (text.empty() || text[0] == ';' || equals == std::string::npos) continue;
			Row row;
			row.questSpec = RideShares::Trim(text.substr(0, equals));
			FormSpec::Split(text.substr(equals + 1).c_str(), row.leaderSpecs);
			if (row.questSpec.empty() || row.leaderSpecs.empty()) continue;
			s_rows.push_back(row);
		}
		Log("hunt squads: %u adoption quests", (UInt32)s_rows.size());
	}

	//editor ids resolve lazily, the runtime map is only complete once data has loaded
	static void Resolve()
	{
		if (s_resolved) return;
		s_resolved = true;
		for (Row& row : s_rows) {
			TESForm* quest = FormSpec::Resolve(row.questSpec);
			row.questID = quest && quest->typeID == kFormType_TESQuest ? quest->refID : 0;
			row.leaders.clear();
			for (const std::string& spec : row.leaderSpecs) {
				TESForm* base = FormSpec::Resolve(spec);
				if (base && base->typeID == kFormType_TESNPC) row.leaders.push_back(base->refID);
			}
			Log("hunt squads: %s %s, %u of %u leader bases loaded", row.questSpec.c_str(), row.questID ? "found" : "missing",
				(UInt32)row.leaders.size(), (UInt32)row.leaderSpecs.size());
		}
	}

	static Row* RowFor(UInt32 questID)
	{
		if (!questID) return nullptr;
		for (Row& row : s_rows)
			if (row.questID == questID) return &row;
		return nullptr;
	}

	bool Owns(unsigned questID)
	{
		Resolve();
		Row* row = RowFor(questID);
		return row && !row->leaders.empty();
	}

	const std::vector<unsigned>& Squad(unsigned questID)
	{
		Row* row = RowFor(questID);
		return row ? row->squad : s_none;
	}

	static Row* RowOfLeader(UInt32 baseID)
	{
		for (Row& row : s_rows) {
			if (!row.questID) continue;
			for (UInt32 id : row.leaders)
				if (id == baseID) return &row;
		}
		return nullptr;
	}

	//reference ids only under the native lock, everything else after it is released
	static void Snapshot(TESObjectCELL* cell)
	{
		cell->RefLockEnter();
		for (auto it = cell->objectList.Begin(); (bool)it; ++it) {
			TESObjectREFR* ref = it.Get();
			if (!ref || !ref->IsActor() || !ref->baseForm) continue;
			if (RowOfLeader(ref->baseForm->refID)) s_snapshot.push_back(ref->refID);
		}
		cell->RefLockLeave();
	}

	//the leader, then every other actor its enable parent enables with it
	static void SquadOf(Actor* leader, std::vector<unsigned>& out)
	{
		out.clear();
		out.push_back(leader->refID);
		auto* parent = (ExtraEnableStateParent*)leader->extraDataList.GetByType(kXData_ExtraEnableStateParent);
		TESObjectREFR* marker = parent ? parent->parentRef : nullptr;
		auto* children = marker ? (ExtraEnableStateChildren*)marker->extraDataList.GetByType(kXData_ExtraEnableStateChildren) : nullptr;
		if (!children) return;
		for (auto it = children->children.Begin(); (bool)it && out.size() < kMaxSquad; ++it) {
			TESObjectREFR* child = it.Get();
			if (!child || child == leader || !child->IsActor() || child->IsDeleted()) continue;
			out.push_back(child->refID);
		}
	}

	static void Consider(UInt32 refID, const NiVector3& centre)
	{
		if (s_counted.count(refID)) return;
		TESForm* form = LookupForm(refID);
		if (!form || !form->IsActor()) return;
		Actor* leader = static_cast<Actor*>(form);
		if (leader->IsDeleted() || leader->GetDisabled() || leader->GetDead() || !leader->baseForm) return;
		float dx = leader->position.x - centre.x, dy = leader->position.y - centre.y;
		if (dx * dx + dy * dy > kSquadReach * kSquadReach) return;
		Row* row = RowOfLeader(leader->baseForm->refID);
		if (!row) return;
		std::vector<unsigned> squad;
		SquadOf(leader, squad);
		//the encounter counts it, a quest not running yet leaves the leader for the next poll
		if (!Encounters::NewSquad(row->questID)) return;
		row->squad = squad;
		s_counted.insert(refID);
		Log("hunt squads: %s new squad, leader %08X and %u more", row->questSpec.c_str(), refID, (UInt32)squad.size() - 1);
	}

	void Update(float dt)
	{
		s_poll -= dt;
		s_persistentPoll -= dt;
		if (s_poll > 0 || s_rows.empty()) return;
		s_poll = kPollSeconds;
		if (!Traffic::Enabled()) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TES* tes = TES::GetSingleton();
		if (!pc || !pc->parentCell || pc->parentCell->IsInterior() || !tes || tes->currentInterior) return;
		if (!Traffic::WorldAllowed()) return;
		Resolve();
		GridCellArray* grid = tes->gridCellArray;
		if (!grid || !grid->gridCells) return;
		s_snapshot.clear();
		UInt32 cells = grid->gridSize * grid->gridSize;
		for (UInt32 index = 0; index < cells; index++) {
			TESObjectCELL* cell = grid->gridCells[index];
			if (cell && !cell->IsInterior()) Snapshot(cell);
		}
		if (s_persistentPoll <= 0) {
			s_persistentPoll = kPersistentPollSeconds;
			TESWorldSpace* world = pc->parentCell->worldSpace;
			if (world && world->cell) Snapshot(world->cell);
		}
		NiVector3 centre = pc->position;
		for (UInt32 refID : s_snapshot) Consider(refID, centre);
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord(kRecordType, kRecordVersion)) return;
		UInt32 count = (UInt32)s_counted.size();
		ser->WriteRecordData(&count, sizeof count);
		for (UInt32 id : s_counted) ser->WriteRecordData(&id, sizeof id);
		UInt32 rows = 0;
		for (const Row& row : s_rows) rows += row.questID ? 1 : 0;
		ser->WriteRecordData(&rows, sizeof rows);
		for (const Row& row : s_rows) {
			if (!row.questID) continue;
			UInt32 size = (UInt32)row.squad.size();
			ser->WriteRecordData(&row.questID, sizeof row.questID);
			ser->WriteRecordData(&size, sizeof size);
			for (unsigned id : row.squad) {
				UInt32 value = id;
				ser->WriteRecordData(&value, sizeof value);
			}
		}
	}

	static bool ReadU32(NVSESerializationInterface* ser, UInt32& out)
	{
		return ser->ReadRecordData(&out, sizeof out) == sizeof out;
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!s_load.ClaimRecord() || version != kRecordVersion) {
			Log("hunt squads: rejected save record version %u length %u", version, length);
			return;
		}
		Resolve();
		s_counted.clear();
		for (Row& row : s_rows) row.squad.clear();
		UInt32 count = 0;
		if (!ReadU32(ser, count) || count > kMaxSaved) return;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 saved = 0, id = 0;
			if (!ReadU32(ser, saved)) return;
			if (ser->ResolveRefID(saved, &id) && id) s_counted.insert(id);
		}
		UInt32 rows = 0;
		if (!ReadU32(ser, rows) || rows > kMaxSaved) return;
		for (UInt32 r = 0; r < rows; r++) {
			UInt32 savedQuest = 0, questID = 0, size = 0;
			if (!ReadU32(ser, savedQuest) || !ReadU32(ser, size) || size > kMaxSquad) return;
			std::vector<unsigned> squad;
			for (UInt32 i = 0; i < size; i++) {
				UInt32 saved = 0, id = 0;
				if (!ReadU32(ser, saved)) return;
				if (ser->ResolveRefID(saved, &id) && id) squad.push_back(id);
			}
			Row* row = ser->ResolveRefID(savedQuest, &questID) ? RowFor(questID) : nullptr;
			if (row) row->squad = squad;
		}
		Log("hunt squads: %u squads counted after load", (UInt32)s_counted.size());
	}

	void PrepareLoad()
	{
		s_load.CallbackStarted();
		s_counted.clear();
		for (Row& row : s_rows) row.squad.clear();
	}

	void OnWorldReset(bool loadingSave)
	{
		s_poll = s_persistentPoll = 0;
		s_snapshot.clear();
		if (loadingSave) {
			s_before.counted = s_counted;
			s_before.squads.clear();
			for (const Row& row : s_rows) s_before.squads.push_back(row.squad);
			s_load.BeginAttempt();
		} else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) {
			s_counted = s_before.counted;
			for (size_t i = 0; i < s_rows.size() && i < s_before.squads.size(); i++) s_rows[i].squad = s_before.squads[i];
		} else if (action == HorseOwnershipPolicy::kLoadFinishClear) {
			s_counted.clear();
			for (Row& row : s_rows) row.squad.clear();
		}
	}

	void ClearPersistent(bool loadingSave)
	{
		s_counted.clear();
		for (Row& row : s_rows) row.squad.clear();
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_before = Saved();
		s_load.Reset();
	}
}
