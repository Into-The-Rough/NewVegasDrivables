#ifndef ROADSIDE_REMAINS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "SceneApi.h"
#include "Log.h"
#endif
#include "RoadsideRemains.h"
#include "RoadsideSignProfiles.h"
#include "RoadsideStreetPlacements.h"
#include <cmath>
#include <cstring>

namespace Drivables::RoadsideRemains
{
	using RoadsideSigns::Profile;
	constexpr unsigned kSlots = 128;
	constexpr float kSweepInterval = 1.0f;
	constexpr float kPoseMatch = 0.5f;

#ifndef ROADSIDE_REMAINS_TEST
	//attached exterior cells only, the cell ref lock is held for the walk and never across a callback
	template<class Visit> static bool ForEachLoadedRef(Visit&& visit)
	{
		auto tes = TES::GetSingleton();
		if (!tes || tes->currentInterior || !tes->gridCellArray) return false;
		auto grid = tes->gridCellArray;
		if (!grid->gridCells || !grid->gridSize || grid->gridSize > 15) return false;
		for (auto it = grid->Begin(); (bool)it; ++it) {
			TESObjectCELL* cell = *it;
			if (!cell || !cell->IsAttached()) continue;
			ThisCall<void>(0x541AC0, cell);
			for (auto refs = cell->objectList.Begin(); (bool)refs; ++refs)
				if (*refs) visit(*refs);
			ThisCall<void>(0x541AE0, cell);
		}
		return true;
	}

	static bool Attached(TESObjectREFR* ref) { return ref->parentCell && ref->parentCell->IsAttached(); }
#endif

	struct Source { unsigned refID; const Profile* profile; float x, y, z; bool disabled, kept; };
	static bool s_sweep = true, s_busy = false;
	static float s_timer = 0;
	static const void* s_sweptCell = nullptr;

	static const Profile* Kept(unsigned sourceBase, float scale)
	{
		if (!std::isfinite(scale)) return nullptr;
		for (const auto& profile : RoadsideSigns::profiles)
			if (profile.baseID == sourceBase && profile.keptLow && std::fabs(profile.scale - scale) <= .001f) return &profile;
		return nullptr;
	}

	static TESForm* KeptForm(const Profile& profile, unsigned char modIndex)
	{
		if (!profile.keptLow || modIndex == 0xFF) return nullptr;
		auto base = LookupForm(((unsigned)modIndex << 24) | profile.keptLow);
		return base && base->typeID == kFormType_TESObjectSTAT && base->GetEditorID()
			&& !std::strcmp(base->GetEditorID(), profile.keptMarker) ? base : nullptr;
	}

	bool Ready(const Profile& profile, unsigned char modIndex) { return KeptForm(profile, modIndex) != nullptr; }

	static TESObjectREFR* Resolve(unsigned id, unsigned baseID)
	{
		auto form = id ? LookupForm(id) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->baseForm && ref->baseForm->refID == baseID && !ref->IsDeleted() ? ref : nullptr;
	}

	static bool PlaceAt(TESObjectREFR* source, const Profile& profile, unsigned char modIndex, const char* why)
	{
		auto base = KeptForm(profile, modIndex);
		if (!base || !source || !source->parentCell) return false;
		const unsigned sourceID = source->refID, baseID = base->refID;
		//placeatme with no distance copies the source's position and rotation into the new reference
		auto kept = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, source, base, 1, 0, 0, 0.0f);
		bool placed = kept && kept->typeID == kFormType_TESObjectREFR && kept->baseForm
			&& kept->baseForm->refID == baseID && (kept->refID >> 24) == 0xFF;
		Log("remains: %s %08X for source %08X (%s)", placed ? "placed" : "failed", placed ? kept->refID : 0, sourceID, why);
		return placed;
	}

	bool Place(TESObjectREFR* source, const Profile& profile, unsigned char modIndex)
	{
		if (s_busy) return false;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		return PlaceAt(source, profile, modIndex, "strike");
	}

	static void Sweep(unsigned char modIndex)
	{
		Source sources[kSlots];
		unsigned sourceCount = 0;
		for (const auto& placement : RoadsideSigns::streetPlacements) {
			if (sourceCount == kSlots) break;
			auto ref = Resolve(placement.refID, placement.baseID);
			const auto profile = ref ? Kept(placement.baseID, ref->scale) : nullptr;
			if (!profile || !Attached(ref)) continue;
			const char* path = ((TESObjectSTAT*)ref->baseForm)->model.GetModelPath();
			if (!path || _stricmp(path, profile->sourcePath)) continue;
			sources[sourceCount++] = {ref->refID, profile, ref->position.x, ref->position.y, ref->position.z,
				ref->GetDisabled(), false};
		}
		unsigned remains[kSlots], remainsBases[kSlots], remainsCount = 0;
		bool walked = ForEachLoadedRef([&](TESObjectREFR* ref) {
			if (remainsCount == kSlots || (ref->refID >> 24) != 0xFF || !ref->baseForm || ref->IsDeleted()) return;
			for (const auto& profile : RoadsideSigns::profiles)
				if (profile.keptLow && ref->baseForm->refID == (((unsigned)modIndex << 24) | profile.keptLow)) {
					remains[remainsCount] = ref->refID; remainsBases[remainsCount++] = ref->baseForm->refID;
					return;
				}
		});
		if (!walked) return;
		unsigned stale[kSlots], staleCount = 0;
		for (unsigned i = 0; i < remainsCount; ++i) {
			auto kept = Resolve(remains[i], remainsBases[i]);
			if (!kept) continue;
			Source* owner = nullptr;
			for (unsigned s = 0; s < sourceCount && !owner; ++s) {
				auto& source = sources[s];
				float dx = source.x - kept->position.x, dy = source.y - kept->position.y, dz = source.z - kept->position.z;
				if ((((unsigned)modIndex << 24) | source.profile->keptLow) == remainsBases[i]
					&& dx*dx + dy*dy + dz*dz <= kPoseMatch*kPoseMatch) owner = &source;
			}
			if (owner && owner->disabled && !owner->kept) owner->kept = true;
			else {
				stale[staleCount++] = remains[i];
				Log("remains: removed %08X source %08X reason %s", remains[i], owner ? owner->refID : 0,
					!owner ? "no-source" : !owner->disabled ? "source-restored" : "duplicate");
			}
		}
		//every change happens after the walk, by id, so a removal callback cannot invalidate the scan
		for (unsigned i = 0; i < staleCount; ++i)
			if (auto form = LookupForm(stale[i])) DeleteTemporaryReference((TESObjectREFR*)form);
		for (unsigned s = 0; s < sourceCount; ++s) {
			const auto& source = sources[s];
			if (!source.disabled || source.kept) continue;
			auto ref = Resolve(source.refID, source.profile->baseID);
			if (ref && ref->GetDisabled()) PlaceAt(ref, *source.profile, modIndex, "sweep");
		}
	}

	void Update(float dt, unsigned char modIndex)
	{
		if (s_busy || !std::isfinite(dt) || dt < 0 || modIndex == 0xFF) return;
		auto player = PlayerCharacter::GetSingleton();
		if (!player) return;
		s_timer -= dt;
		if (!s_sweep && s_timer > 0 && player->parentCell == s_sweptCell) return;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		s_sweep = false;
		s_timer = kSweepInterval;
		s_sweptCell = player->parentCell;
		Sweep(modIndex);
	}

	void Reset() { s_sweep = true; }
}
