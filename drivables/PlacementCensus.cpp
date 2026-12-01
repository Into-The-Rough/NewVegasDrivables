#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameExtraData.h"
#include "PlacementCensus.h"
#include "CensusKinds.h"
#include "FormName.h"
#include "SceneApi.h"
#include "Traffic.h"
#include "Log.h"
#include "src/BuildMode.h"
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <vector>

namespace Drivables::PlacementCensus {
	constexpr float kPollSeconds = 1.0f;
	constexpr float kPersistentPollSeconds = 10.0f;
	constexpr float kCellUnits = 4096.0f;
	constexpr UInt32 kEvaluationsPerPoll = 16;
	constexpr UInt8 kUnresolvedPolls = 10;
	constexpr UInt32 kTemplateDepth = 6;
	constexpr UInt32 kFactionsLogged = 8;
	constexpr UInt32 kCreatedFormMask = 0xFF000000;
	constexpr UInt32 kEssentialTest = 0x87F3D0;
	constexpr size_t kMaxRecords = 8192;
	//a placement this far from the draw centre weighs half of one standing on it
	constexpr float kHalfWeightDistance = 2000.0f;

	struct Seen {
		bool evaluated = false;
		bool enabled = false;
		UInt8 unresolvedPolls = 0;
	};

	struct Record {
		UInt32 base = 0;
		UInt32 world = 0;
		float x = 0, y = 0;
		int kind = kUnrecognised;
	};

	static bool s_logging = false;
	static bool s_full = false;
	static float s_poll = 0;
	static float s_persistentPoll = 0;
	static std::unordered_map<UInt32, Seen> s_seen;
	static std::unordered_map<UInt32, Record> s_records;
	static std::vector<UInt32> s_snapshot;

	void Configure(bool logging)
	{
		if constexpr (!BuildMode::Testing) logging = false;
		s_logging = logging;
		if (logging) Log("census: logging actor placements in the loaded exterior cells");
	}

	void OnWorldReset()
	{
		s_seen.clear();
		s_records.clear();
		s_snapshot.clear();
		s_poll = s_persistentPoll = 0;
		s_full = false;
	}

	const char* KindName(int kind)
	{
		return CensusKinds::Name(kind);
	}

	unsigned RecordCount()
	{
		return (unsigned)s_records.size();
	}

	static const char* Plugin(UInt32 formID)
	{
		if ((formID & kCreatedFormMask) == kCreatedFormMask) return "created";
		DataHandler* data = DataHandler::GetSingleton();
		const char* name = data ? data->GetNthModName(formID >> 24) : nullptr;
		return name && *name ? name : "?";
	}

	static const char* TypeName(TESForm* form)
	{
		if (!form) return "none";
		switch (form->typeID) {
			case kFormType_TESNPC: return "npc";
			case kFormType_TESCreature: return "creature";
			case kFormType_TESLevCharacter: return "lvln";
			case kFormType_TESLevCreature: return "lvlc";
			default: return "other";
		}
	}

	static const char* Name(TESForm* form)
	{
		const char* name = FormFullName(form);
		return name ? name : "";
	}

	static bool IsActorBase(TESForm* form)
	{
		return form && (form->typeID == kFormType_TESNPC || form->typeID == kFormType_TESCreature);
	}

	static bool IsLeveledList(TESForm* form)
	{
		return form && (form->typeID == kFormType_TESLevCharacter || form->typeID == kFormType_TESLevCreature);
	}

	static TESWorldSpace* WorldOf(Actor* actor)
	{
		TESObjectCELL* cell = actor->parentCell;
		return cell ? cell->worldSpace : nullptr;
	}

	//the template chain as the engine reads it (0x47CDD0): templateActor and templateFlags, no actor flag
	static bool TemplateChain(char* out, size_t size, TESForm* start)
	{
		size_t used = 0;
		bool reachesList = false;
		if (out && size) out[0] = 0;
		TESForm* form = start;
		for (UInt32 depth = 0; depth < kTemplateDepth && IsActorBase(form); depth++) {
			TESActorBase* base = static_cast<TESActorBase*>(form);
			TESForm* next = base->baseData.templateActor;
			if (!next) break;
			if (out) {
				int wrote = snprintf(out + used, size - used, "%s%08X %s \"%s\" (%s) tflags %03X", used ? " > " : "", next->refID,
					TypeName(next), Name(next), Plugin(next->refID), base->baseData.templateFlags);
				if (wrote > 0 && (size_t)wrote < size - used) used += (size_t)wrote;
			}
			if (IsLeveledList(next)) {
				reachesList = true;
				break;
			}
			form = next;
		}
		if (out && !used) snprintf(out, size, "none");
		return reachesList;
	}

	static void Factions(char* out, size_t size, TESForm* resolved)
	{
		size_t used = 0;
		out[0] = 0;
		if (!IsActorBase(resolved)) return;
		UInt32 count = 0;
		for (auto it = static_cast<TESActorBase*>(resolved)->baseData.factionList.Begin(); (bool)it && count < kFactionsLogged; ++it) {
			FactionListData* entry = it.Get();
			if (!entry || !entry->faction) continue;
			int wrote = snprintf(out + used, size - used, "%s%08X %s", used ? ", " : "", entry->faction->refID, Name(entry->faction));
			if (wrote < 0 || (size_t)wrote >= size - used) break;
			used += (size_t)wrote;
			count++;
		}
	}

	//the first test a placement fails, or nullptr when it seeds traffic. persistence and respawn are reported, not tested
	static const char* Rejection(Actor* actor, TESForm* resolved, TESForm* original, bool leveled, int kind)
	{
		if (!resolved || resolved->typeID != kFormType_TESNPC) return "not an npc";
		if (!leveled) return "not from a leveled list or a leveled template";
		if (actor->isTeammate) return "teammate";
		TESForm* placed = IsActorBase(original) ? original : resolved;
		if (placed->IsPersistentOrQuestItem()) return "quest base";
		if (ThisCall<bool>(kEssentialTest, actor)) return "essential";
		if (kind == kUnrecognised) return "unrecognised kind";
		return nullptr;
	}

	static void Report(Actor* actor, const char* where, TESForm* original, TESForm* chainStart, const char* rejection, int kind)
	{
		TESForm* resolved = actor->baseForm;
		auto* lvl = (ExtraLeveledCreature*)actor->extraDataList.GetByType(kXData_ExtraLeveledCreature);
		TESForm* lvlActor = lvl ? lvl->actorBase : nullptr;
		const NiVector3& at = actor->position;
		char chain[512], factions[512];
		TemplateChain(chain, sizeof chain, chainStart);
		Factions(factions, sizeof factions, resolved);
		UInt32 resolvedFlags = static_cast<TESActorBase*>(resolved)->baseData.flags;
		UInt32 originalFlags = IsActorBase(original) ? static_cast<TESActorBase*>(original)->baseData.flags : 0;
		Log("census: %08X (%s) %s at %.0f %.0f cell %d %d, %s%s%s | kind %s, %s",
			actor->refID, Plugin(actor->refID), where, at.x, at.y, (int)floorf(at.x / kCellUnits), (int)floorf(at.y / kCellUnits),
			actor->GetDisabled() ? "disabled" : "enabled", actor->GetDead() ? ", dead" : "", actor->IsPersistent() ? ", persistent" : "",
			KindName(kind), rejection ? rejection : "eligible");
		Log("census:   resolved %08X %s \"%s\" (%s) respawn %d essential %d | leveled extra %s, original %08X %s \"%s\" (%s) respawn %d, extra actor %08X %s",
			resolved->refID, TypeName(resolved), Name(resolved), Plugin(resolved->refID),
			(resolvedFlags & TESActorBaseData::kFlags_Respawn) != 0, (resolvedFlags & TESActorBaseData::kFlags_Essential) != 0,
			lvl ? "yes" : "no", original ? original->refID : 0, TypeName(original), Name(original),
			original ? Plugin(original->refID) : "-", (originalFlags & TESActorBaseData::kFlags_Respawn) != 0,
			lvlActor ? lvlActor->refID : 0, TypeName(lvlActor));
		Log("census:   templates from %08X: %s | factions %s", chainStart->refID, chain, factions[0] ? factions : "none");
	}

	//classifies a placement once, a seeding one is filed under its kind with the base it was placed from
	static void Evaluate(Actor* actor, const char* where)
	{
		TESForm* resolved = actor->baseForm;
		auto* lvl = (ExtraLeveledCreature*)actor->extraDataList.GetByType(kXData_ExtraLeveledCreature);
		TESForm* original = lvl ? lvl->baseForm : nullptr;
		TESForm* chainStart = IsActorBase(original) ? original : resolved;
		bool leveled = TemplateChain(nullptr, 0, chainStart) || IsLeveledList(original);
		TESWorldSpace* placedWorld = WorldOf(actor);
		int kind = resolved->typeID == kFormType_TESNPC ? CensusKinds::Of(actor, placedWorld ? placedWorld->refID : 0) : kUnrecognised;
		const char* rejection = Rejection(actor, resolved, original, leveled, kind);
		if (s_logging) Report(actor, where, original, chainStart, rejection, kind);
		if (rejection) return;
		if (s_records.size() >= kMaxRecords) {
			if (!s_full) Log("census: %u placements recorded, the rest of this session is not", (UInt32)kMaxRecords);
			s_full = true;
			return;
		}
		TESWorldSpace* world = WorldOf(actor);
		Record& record = s_records[actor->refID];
		//a list placed straight rolls again when placed, a templated npc resolves its template, never the temporary base
		record.base = original ? original->refID : chainStart->refID;
		record.kind = kind;
		record.world = world ? world->refID : 0;
		record.x = actor->position.x;
		record.y = actor->position.y;
	}

	//reference ids only under the native lock, everything else after it is released
	static void Snapshot(TESObjectCELL* cell, const NiVector3* centre, float reach)
	{
		cell->RefLockEnter();
		for (auto it = cell->objectList.Begin(); (bool)it; ++it) {
			TESObjectREFR* ref = it.Get();
			if (!ref || !ref->IsActor() || ref->refID == playerRefID || (ref->refID & kCreatedFormMask) == kCreatedFormMask) continue;
			if (centre) {
				float dx = ref->position.x - centre->x, dy = ref->position.y - centre->y;
				if (dx * dx + dy * dy > reach * reach) continue;
			}
			s_snapshot.push_back(ref->refID);
		}
		cell->RefLockLeave();
	}

	static void Process(const char* where, UInt32& budget)
	{
		for (UInt32 refID : s_snapshot) {
			TESForm* form = LookupForm(refID);
			if (!form || !form->IsActor()) continue;
			Actor* actor = static_cast<Actor*>(form);
			if (actor->IsDeleted()) continue;
			Seen& seen = s_seen[refID];
			bool enabled = !actor->GetDisabled();
			if (seen.evaluated) {
				if (s_logging && enabled != seen.enabled) Log("census: %08X is now %s", refID, enabled ? "enabled" : "disabled");
				seen.enabled = enabled;
				auto record = s_records.find(refID);
				if (record != s_records.end()) {
					TESWorldSpace* world = WorldOf(actor);
					record->second.x = actor->position.x;
					record->second.y = actor->position.y;
					if (world) record->second.world = world->refID;
				}
				continue;
			}
			TESForm* resolved = actor->baseForm;
			if (!IsActorBase(resolved)) {
				if (s_logging && seen.unresolvedPolls < kUnresolvedPolls && ++seen.unresolvedPolls == kUnresolvedPolls)
					Log("census: %08X (%s) %s still unresolved after %u polls, base %08X %s", refID, Plugin(refID), where,
						kUnresolvedPolls, resolved ? resolved->refID : 0, TypeName(resolved));
				continue;
			}
			if (!budget) continue;
			budget--;
			Evaluate(actor, where);
			seen.evaluated = true;
			seen.enabled = enabled;
		}
	}

	void Update(float dt)
	{
		s_poll -= dt;
		s_persistentPoll -= dt;
		if (s_poll > 0) return;
		s_poll = kPollSeconds;
		if (!Traffic::Enabled()) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TES* tes = TES::GetSingleton();
		if (!pc || !pc->parentCell || pc->parentCell->IsInterior() || !tes || tes->currentInterior) return;
		if (!Traffic::WorldAllowed()) return;
		GridCellArray* grid = tes->gridCellArray;
		if (!grid || !grid->gridCells) return;
		UInt32 budget = kEvaluationsPerPoll;
		UInt32 cells = grid->gridSize * grid->gridSize;
		for (UInt32 index = 0; index < cells; index++) {
			TESObjectCELL* cell = grid->gridCells[index];
			if (!cell || cell->IsInterior() || !cell->exteriorCoords) continue;
			char where[48];
			snprintf(where, sizeof where, "in cell %d %d", cell->exteriorCoords->x, cell->exteriorCoords->y);
			s_snapshot.clear();
			Snapshot(cell, nullptr, 0);
			Process(where, budget);
		}
		if (s_persistentPoll > 0) return;
		s_persistentPoll = kPersistentPollSeconds;
		TESWorldSpace* world = pc->parentCell->worldSpace;
		TESObjectCELL* persistent = world ? world->cell : nullptr;
		if (!persistent) return;
		s_snapshot.clear();
		Snapshot(persistent, &pc->position, kCellUnits * (float)(grid->gridSize / 2 + 1));
		budget = kEvaluationsPerPoll;
		Process("from the persistent cell", budget);
	}

	bool Draw(const NiVector3& centre, float reach, int kind, double roll, Pick* out)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc && pc->parentCell ? pc->parentCell->worldSpace : nullptr;
		if (!out || !world || reach <= 0) return false;
		struct Candidate {
			UInt32 refID;
			const Record* record;
			float weight;
		};
		static std::vector<Candidate> candidates;
		candidates.clear();
		float total = 0;
		float half2 = kHalfWeightDistance * kHalfWeightDistance;
		for (const auto& [refID, record] : s_records) {
			if (record.world != world->refID || (kind != kUnrecognised && record.kind != kind)) continue;
			float dx = record.x - centre.x, dy = record.y - centre.y;
			float d2 = dx * dx + dy * dy;
			if (d2 > reach * reach) continue;
			TESForm* form = LookupForm(refID);
			if (!form || !form->IsActor()) continue;
			Actor* actor = static_cast<Actor*>(form);
			if (actor->IsDeleted() || actor->GetDisabled() || actor->isTeammate) continue;
			TESForm* base = LookupForm(record.base);
			if (!IsActorBase(base) && !IsLeveledList(base)) continue;
			float weight = 1.0f / (1.0f + d2 / half2);
			candidates.push_back({refID, &record, weight});
			total += weight;
		}
		if (candidates.empty() || !(total > 0)) return false;
		double target = (roll > 0 ? roll : 0) * total;
		const Candidate* chosen = &candidates.back();
		double running = 0;
		for (const Candidate& c : candidates) {
			running += c.weight;
			if (target < running) {
				chosen = &c;
				break;
			}
		}
		out->placement = chosen->refID;
		out->base = chosen->record->base;
		out->kind = chosen->record->kind;
		return true;
	}
}
