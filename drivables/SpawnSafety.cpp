#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameProcess.h"
#include "drivables/SpawnSafety.h"
#include "drivables/SceneApi.h"
#include "drivables/FormSpec.h"
#include "drivables/Hostility.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdlib>

namespace Drivables::SpawnSafety
{
	constexpr unsigned kMaxSources = 64;
	constexpr unsigned kMaxFighters = 64;
	constexpr unsigned kMaxAnchors = 64;
	//a rider starts moving at once, so a point just outside the falloff edge is still refused
	constexpr float kRadiationMargin = 300.0f;
	//wider than any default view so a ref at the screen edge counts as seen
	constexpr float kViewHalfAngle = 1.2217305f;

	struct Source { float x, y, z, radius; };
	struct Fighter { float x, y; };

	static float s_combatClearance = 1500.0f;
	static Source s_sources[kMaxSources];
	static unsigned s_sourceCount = 0;
	static Fighter s_fighters[kMaxFighters];
	static unsigned s_fighterCount = 0;
	static bool s_playerFighting = false;
	static SpawnPoints::Anchor s_anchors[kMaxAnchors];
	static unsigned s_anchorCount = 0;
	//the snapshot's town rule, the anchors themselves stay whole for destination arrivals
	static bool s_avoidTowns = true;
	static BGSListForm* s_anchorList = nullptr;
	static bool s_anchorListResolved = false;
	constexpr unsigned kMaxResidents = 256;
	//how far from a point the people placed there count as living at it, and how far from the player they are noted
	constexpr float kResidentReach = 4000.0f;
	constexpr float kResidentNoted = 14000.0f;
	struct Resident {
		UInt32 refID;
		float x, y;
	};
	static Resident s_residents[kMaxResidents];
	static unsigned s_residentCount = 0;
	static NiVector3 s_origin;
	constexpr unsigned kMaxZones = 64;
	constexpr const char* kZones = ".\\Data\\config\\drivables\\patrols\\radiation.ini";
	struct Zone {
		UInt32 world;
		Source source;
		UInt32 sourceID, parentID;
		bool startsDisabled, parentOpposite;
	};
	static Zone s_zones[kMaxZones];
	static unsigned s_zoneCount = 0;
	static bool s_zonesRead = false;
	static UInt32 s_world = 0;

	void Configure(float combatClearance)
	{
		s_combatClearance = combatClearance > 0 ? combatClearance : 0;
	}

	//XRDS on any ref record loads into ExtraRadius (0x5C) on its own list, ExtraDataList::Load 0x4144A0
	static float RefRadius(TESObjectREFR* ref)
	{
		auto* radius = (ExtraRadius*)ref->extraDataList.GetByType(kXData_ExtraRadius);
		return radius && radius->radius > 0 ? radius->radius : 0;
	}

	//the engine reads ExtraRadiation (0x5D) and ExtraRadius off the source ref's own list,
	//exposure is rads * clamp((radius - distance) / radius, 0, 1) at 0x648E50
	static void NoteSource(TESObjectREFR* ref)
	{
		if (s_sourceCount >= kMaxSources || !ref || ref->IsDeleted() || ref->GetDisabled()) return;
		auto* rads = (ExtraRadiation*)ref->extraDataList.GetByType(kXData_ExtraRadiation);
		if (!rads || !(rads->radiation > 0)) return;
		float radius = RefRadius(ref);
		if (radius > 0) s_sources[s_sourceCount++] = {ref->position.x, ref->position.y, ref->position.z, radius};
	}

	//a source is known only while its own cell is loaded, tools/build_radiation_zones.py lists the ones wider than that reaches
	//the low id of a Plugin|hex spec in the plugin of a form already resolved from the same list entry
	static UInt32 Sibling(const char* spec, UInt32 resolved)
	{
		const char* bar = strchr(spec, '|');
		UInt32 low = bar ? strtoul(bar + 1, nullptr, 16) : 0;
		return low && low <= 0xFFFFFF ? (resolved & 0xFF000000) | low : 0;
	}

	//a listed source counts while it is switched on: by the ref itself when it is in memory, else by its enable
	//parent, else by how it starts
	static bool Live(const Zone& zone)
	{
		TESForm* form = zone.sourceID ? LookupForm(zone.sourceID) : nullptr;
		if (form && form->GetIsReference()) {
			auto* ref = (TESObjectREFR*)form;
			return !ref->IsDeleted() && !ref->GetDisabled();
		}
		form = zone.parentID ? LookupForm(zone.parentID) : nullptr;
		if (form && form->GetIsReference()) return ((TESObjectREFR*)form)->GetDisabled() == zone.parentOpposite;
		return !zone.startsDisabled;
	}

	static void ReadZones()
	{
		if (s_zonesRead) return;
		s_zonesRead = true;
		UInt32 count = GetPrivateProfileIntA("Zones", "iZones", 0, kZones);
		for (UInt32 i = 0; i < count && s_zoneCount < kMaxZones; i++) {
			char section[16], world[80] = {}, at[96] = {}, radius[32] = {}, self[80] = {}, parent[80] = {};
			sprintf_s(section, "Zone%u", i);
			GetPrivateProfileStringA(section, "sWorld", "", world, sizeof world, kZones);
			GetPrivateProfileStringA(section, "sSource", "", self, sizeof self, kZones);
			GetPrivateProfileStringA(section, "sEnableParent", "", parent, sizeof parent, kZones);
			GetPrivateProfileStringA(section, "fAt", "", at, sizeof at, kZones);
			GetPrivateProfileStringA(section, "fRadius", "", radius, sizeof radius, kZones);
			TESForm* form = FormSpec::Resolve(world);
			Source source = {};
			source.radius = (float)atof(radius);
			if (!form || form->typeID != kFormType_TESWorldSpace || !(source.radius > 0)
				|| sscanf_s(at, "%f,%f,%f", &source.x, &source.y, &source.z) != 3) continue;
			//the tool lists a world, its sources and their parents from one master
			s_zones[s_zoneCount++] = {form->refID, source, Sibling(self, form->refID), Sibling(parent, form->refID),
				GetPrivateProfileIntA(section, "bStartsDisabled", 0, kZones) != 0,
				GetPrivateProfileIntA(section, "bParentOpposite", 0, kZones) != 0};
		}
		Log("spawn safety: %u wide radiation sources listed", s_zoneCount);
	}

	static bool Irradiated(const Source& s, const NiVector3& at)
	{
		float dx = at.x - s.x, dy = at.y - s.y, dz = at.z - s.z;
		float reach = s.radius + kRadiationMargin;
		return dx * dx + dy * dy + dz * dz < reach * reach;
	}

	//the circles a destination is reached at the edge of: the town anchors and a world's wide radiation
	static unsigned ArrivalRings(TESWorldSpace* world, SpawnPoints::Anchor* out)
	{
		ReadZones();
		unsigned count = 0;
		for (unsigned i = 0; i < s_anchorCount; i++) out[count++] = s_anchors[i];
		for (unsigned i = 0; i < s_zoneCount; i++)
			if (world && s_zones[i].world == world->refID && Live(s_zones[i]))
				out[count++] = {s_zones[i].source.x, s_zones[i].source.y, s_zones[i].source.radius + kRadiationMargin};
		return count;
	}

	//the people at a place: the ones a plugin put there and the riders and other spawns passing through
	static void NoteResident(TESObjectREFR* ref)
	{
		if (s_residentCount >= kMaxResidents || !ref || ref->typeID != kFormType_Character
			|| ref == PlayerCharacter::GetSingleton() || ref->IsDeleted() || ref->GetDisabled() || ((Actor*)ref)->GetDead()) return;
		float dx = ref->position.x - s_origin.x, dy = ref->position.y - s_origin.y;
		if (dx * dx + dy * dy > kResidentNoted * kResidentNoted) return;
		s_residents[s_residentCount++] = {ref->refID, ref->position.x, ref->position.y};
	}

	//persistent anchor refs stay loaded, a disabled one is off
	static void NoteAnchors()
	{
		s_anchorCount = 0;
		if (!s_anchorListResolved) {
			s_anchorListResolved = true;
			//0x483A00 = console editor-id lookup, the runtime map keeps form lists
			TESForm* form = ((TESForm * (__cdecl*)(const char*))0x483A00)("DrvTownAnchors");
			s_anchorList = form && form->typeID == kFormType_BGSListForm ? (BGSListForm*)form : nullptr;
			Log("spawn safety: %s", s_anchorList ? "DrvTownAnchors keeps spawns out of towns" : "no DrvTownAnchors form list");
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc && pc->parentCell ? pc->parentCell->worldSpace : nullptr;
		if (!s_anchorList || !world) return;
		for (auto node = s_anchorList->list.Head(); node && s_anchorCount < kMaxAnchors; node = node->next) {
			TESForm* entry = node->data;
			if (!entry || entry->typeID != kFormType_TESObjectREFR) continue;
			auto* ref = (TESObjectREFR*)entry;
			if (ref->IsDeleted() || ref->GetDisabled() || ref->GetParentWorld() != world) continue;
			float radius = RefRadius(ref);
			if (radius > 0) s_anchors[s_anchorCount++] = {ref->position.x, ref->position.y, radius};
		}
	}

	static void WalkCell(TESObjectCELL* cell)
	{
		if (!cell) return;
		//cell ref list lock and unlock
		((void(__thiscall*)(TESObjectCELL*))0x541AC0)(cell);
		for (auto it = cell->objectList.Begin(); (bool)it; ++it) {
			NoteSource(it.Get());
			NoteResident(it.Get());
		}
		((void(__thiscall*)(TESObjectCELL*))0x541AE0)(cell);
	}

	void Begin(bool avoidCombat, bool avoidTowns)
	{
		s_sourceCount = 0;
		s_fighterCount = 0;
		s_playerFighting = false;
		NoteAnchors();
		s_avoidTowns = avoidTowns;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TES* tes = TES::GetSingleton();
		ReadZones();
		s_world = pc && pc->parentCell && pc->parentCell->worldSpace ? pc->parentCell->worldSpace->refID : 0;
		s_residentCount = 0;
		if (pc) s_origin = pc->position;
		if (!pc || !pc->parentCell) return;
		GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
		if (grid && grid->gridCells) {
			UInt32 cells = grid->gridSize * grid->gridSize;
			for (UInt32 i = 0; i < cells; i++) WalkCell(grid->gridCells[i]);
		}
		if (TESWorldSpace* world = pc->parentCell->worldSpace) WalkCell(world->cell);
		if (!avoidCombat) return;
		s_playerFighting = pc->pcInCombat;
		ProcessManager* pm = ProcessManager::Get();
		if (!pm) return;
		unsigned walked = 0;
		for (auto n = pm->highActors.Head(); n && walked++ < 512 && s_fighterCount < kMaxFighters; n = n->next) {
			Actor* actor = n->data;
			if (!actor || actor == pc || !actor->isInCombat || actor->GetDead()) continue;
			s_fighters[s_fighterCount++] = { actor->position.x, actor->position.y };
		}
	}

	bool Clear(const NiVector3& at, const char** why)
	{
		if (InTown(at)) {
			if (why) *why = "inside town limits";
			return false;
		}
		return ClearOfDanger(at, why);
	}

	bool Unwelcome(unsigned actorID, const NiVector3& at, unsigned* who)
	{
		for (unsigned i = 0; i < s_residentCount; i++) {
			float dx = at.x - s_residents[i].x, dy = at.y - s_residents[i].y;
			if (dx * dx + dy * dy > kResidentReach * kResidentReach
				|| (!Hostility::Attacks(s_residents[i].refID, actorID) && !Hostility::Attacks(actorID, s_residents[i].refID))) continue;
			if (who) *who = s_residents[i].refID;
			return true;
		}
		return false;
	}

	bool ClearOfDanger(const NiVector3& at, const char** why)
	{
		bool irradiated = false;
		for (unsigned i = 0; i < s_sourceCount && !irradiated; i++) irradiated = Irradiated(s_sources[i], at);
		for (unsigned i = 0; i < s_zoneCount && !irradiated; i++)
			irradiated = s_zones[i].world == s_world && Irradiated(s_zones[i].source, at) && Live(s_zones[i]);
		if (irradiated) {
			if (why) *why = "radiation";
			return false;
		}
		if (s_playerFighting) {
			if (why) *why = "player in combat";
			return false;
		}
		float clear2 = s_combatClearance * s_combatClearance;
		for (unsigned i = 0; i < s_fighterCount; i++) {
			float dx = at.x - s_fighters[i].x, dy = at.y - s_fighters[i].y;
			if (dx * dx + dy * dy < clear2) {
				if (why) *why = "combat nearby";
				return false;
			}
		}
		return true;
	}

	float OutsideTown(const NiVector3& from, float bearing, float radius, float margin)
	{
		return SpawnPoints::RayExit(s_anchors, s_avoidTowns ? s_anchorCount : 0, from.x, from.y, sinf(bearing), cosf(bearing),
			radius, margin);
	}

	bool InTown(const NiVector3& at)
	{
		return s_avoidTowns && SpawnPoints::InAnchor(s_anchors, s_anchorCount, at.x, at.y);
	}

	struct View { float fx, fy, ex, ey; };

	//scene graph 0x11DEB7C, camera +0xAC, world rotation +0x68 with the view axis in
	//column 0, world translate +0x8C
	static bool CurrentView(View& view)
	{
		UInt8* scene = *(UInt8**)0x11DEB7C;
		UInt8* camera = scene ? *(UInt8**)(scene + 0xAC) : nullptr;
		if (camera) {
			const float* m = (const float*)(camera + 0x68);
			const float* t = (const float*)(camera + 0x8C);
			float flen = sqrtf(m[0] * m[0] + m[3] * m[3]);
			if (flen > 1e-3f) {
				view = {m[0] / flen, m[3] / flen, t[0], t[1]};
				return true;
			}
		}
		//without a usable camera the player's own facing is the view, heading is clockwise from north
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		view = {sinf(pc->rotation.z), cosf(pc->rotation.z), pc->position.x, pc->position.y};
		return true;
	}

	bool InView(TESObjectREFR* ref)
	{
		if (!ref || !ref->GetNiNode_v()) return false;
		return PointInView(ref->position);
	}

	bool PointInView(const NiVector3& at)
	{
		View view;
		if (!CurrentView(view)) return true;
		float dx = at.x - view.ex, dy = at.y - view.ey;
		float dlen = sqrtf(dx * dx + dy * dy);
		if (!(dlen > 1e-3f)) return true;
		return (view.fx * dx + view.fy * dy) / dlen > cosf(kViewHalfAngle);
	}

	float ViewHeading()
	{
		View view;
		return CurrentView(view) ? atan2f(view.fx, view.fy) : 0;
	}

	static double Roll()
	{
		return (double)rand() / ((double)RAND_MAX + 1.0);
	}

	unsigned MarkerBand(unsigned listID, float minReach, float maxReach, SpawnPoints::Marker* out)
	{
		TESForm* form = listID ? LookupForm(listID) : nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!form || form->typeID != kFormType_BGSListForm || !pc || !pc->parentCell) return 0;
		SpawnPoints::Marker listed[SpawnPoints::kMaxMarkers];
		unsigned count = 0;
		for (auto node = ((BGSListForm*)form)->list.Head(); node && count < SpawnPoints::kMaxMarkers; node = node->next) {
			TESForm* entry = node->data;
			auto* marker = entry && entry->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)entry : nullptr;
			if (!marker || marker->IsDeleted() || marker->GetDisabled()) continue;
			//an interior cell has no world, so only an exterior marker matches by worldspace
			TESWorldSpace* world = marker->GetParentWorld();
			if (marker->parentCell != pc->parentCell && (!world || world != pc->parentCell->worldSpace)) continue;
			listed[count++] = {marker->position.x, marker->position.y, marker->position.z, marker->rotation.z};
		}
		return SpawnPoints::Band(listed, count, pc->position.x, pc->position.y, minReach, maxReach, Roll, out,
			SpawnPoints::kMaxMarkers);
	}

	bool MarkerInView(const SpawnPoints::Marker& marker)
	{
		return PointInView(NiVector3(marker.x, marker.y, marker.z));
	}

	bool MarkerUnsafe(const SpawnPoints::Marker& marker, const char** why)
	{
		return !Clear(NiVector3(marker.x, marker.y, marker.z), why);
	}

	//map markers are persistent, so a destination far out of the loaded cells still has its position
	RideDestinations::Destination Destination(unsigned listID, const NiVector3& from)
	{
		RideDestinations::Destination picked;
		TESForm* form = listID ? LookupForm(listID) : nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc && pc->parentCell ? pc->parentCell->worldSpace : nullptr;
		if (!form || form->typeID != kFormType_BGSListForm || !world) return picked;
		NoteAnchors();
		RideDestinations::Place places[RideDestinations::kMaxPlaces];
		unsigned count = 0;
		for (auto node = ((BGSListForm*)form)->list.Head(); node && count < RideDestinations::kMaxPlaces; node = node->next) {
			TESForm* entry = node->data;
			auto* marker = entry && entry->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)entry : nullptr;
			if (!marker || marker->IsDeleted() || marker->GetDisabled() || marker->GetParentWorld() != world) continue;
			places[count++] = {marker->refID, marker->position.x, marker->position.y, marker->position.z};
		}
		SpawnPoints::Anchor rings[kMaxAnchors + kMaxZones];
		RideDestinations::Pick(places, count, rings, ArrivalRings(world, rings), from.x, from.y, Roll(), &picked);
		return picked;
	}

	RideDestinations::Destination DestinationAt(unsigned refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		auto* marker = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		if (!marker) return RideDestinations::Destination();
		NoteAnchors();
		RideDestinations::Place place{marker->refID, marker->position.x, marker->position.y, marker->position.z};
		SpawnPoints::Anchor rings[kMaxAnchors + kMaxZones];
		return RideDestinations::Resolve(place, rings, ArrivalRings(marker->GetParentWorld(), rings));
	}
}
