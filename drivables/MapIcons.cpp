#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameTiles.h"
#include "nvse/nvse/SafeWrite.h"
#include "MapIcons.h"
#include "HitchingRails.h"
#include "HorseOwnership.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>
#include <cstring>
#include <set>
#include <vector>

//visited rails and the active horse are drawn as plain image tiles inside the pip-boy world map. they are not
//map markers or teammates, so fast travel, marker highlighting and companion hooks never see them
namespace Drivables::MapIcons {
	constexpr UInt32 kMapMenuSingleton = 0x11DA368;
	constexpr UInt32 kWorldMapTab = 0x21;
	constexpr char kLayerName[] = "DrvMapLayer";
	constexpr char kLayerXml[] = "Data\\Menus\\Prefabs\\Drivables\\DrivablesMapLayer.xml";
	constexpr char kIconXml[] = "Data\\Menus\\Prefabs\\Drivables\\DrivablesMapIcon.xml";
	constexpr char kRailTexture[] = "Interface\\Drivables\\Map\\hitching_post.dds";
	constexpr char kHorseTexture[] = "Interface\\Drivables\\Map\\horse.dds";

	static std::set<UInt32> s_rails;
	static UInt32 s_revision = 1;
	static Tile* s_layer = nullptr;
	static std::vector<Tile*> s_icons;
	static std::vector<UInt32> s_iconRefs;
	static std::vector<bool> s_iconHorse;
	static UInt32 s_horse = 0;
	static NiVector3 s_drawnHorsePos = {0, 0, 0};
	static size_t s_used = 0;
	static UInt32 s_drawnRevision = 0;
	static TESWorldSpace* s_drawnWorld = nullptr;
	static bool s_xmlFailed = false;

	void ShowRail(UInt32 refID)
	{
		if (refID && s_rails.insert(refID).second) ++s_revision;
	}

	void SetHorse(UInt32 refID)
	{
		if (s_horse == refID) return;
		s_horse = refID;
		++s_revision;
	}

	void ClearRails()
	{
		if (!s_rails.empty()) ++s_revision;
		s_rails.clear();
	}

	static void SetFloat(Tile* tile, UInt32 trait, float value)
	{
		ThisCall<void>(0xA012D0, tile, trait, value, true);
	}

	static float GetFloat(Tile* tile, UInt32 trait)
	{
		return ThisCall<float>(0xA011B0, tile, trait);
	}

	//the layer dies with the map menu, so it is looked up among the map's children every frame
	static bool LayerAlive(Tile* map)
	{
		if (!s_layer) return false;
		for (auto node = map->children.Head(); node; node = node->next)
			if (node->data == s_layer)
				return s_layer->name.m_data && !strcmp(s_layer->name.m_data, kLayerName);
		return false;
	}

	static TESWorldSpace* TopWorld(TESObjectREFR* ref)
	{
		TESObjectCELL* cell = ref->parentCell;
		TESWorldSpace* world = cell && !cell->IsInterior() ? cell->worldSpace : nullptr;
		while (world && world->parent) world = world->parent;
		return world;
	}

	static UInt32 TraitX()
	{
		static const UInt32 id = Tile::TraitNameToIDAdd("_x");
		return id;
	}

	static UInt32 TraitY()
	{
		static const UInt32 id = Tile::TraitNameToIDAdd("_y");
		return id;
	}

	static TESObjectREFR* Ref(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() ? ref : nullptr;
	}

	static bool Place(UInt8* menu, TESWorldSpace* shown, size_t& used, UInt32 refID, bool horse)
	{
		TESObjectREFR* ref = Ref(refID);
		if (!ref || TopWorld(ref) != shown) return true;
		if (used == s_icons.size()) {
			Tile* icon = s_layer->ReadXML(kIconXml);
			if (!icon) {
				Log("map icons: failed to read %s", kIconXml);
				return false;
			}
			s_icons.push_back(icon);
			s_iconRefs.push_back(0);
			s_iconHorse.push_back(false);
		}
		s_iconRefs[used] = refID;
		s_iconHorse[used] = horse;
		Tile* icon = s_icons[used++];
		float mapPos[3] = {};
		ThisCall<float*>(0x79C380, menu, mapPos, ref->position.x, ref->position.y, ref->position.z,
			ref->parentCell->worldSpace);
		ThisCall<void>(0xA01350, icon, kTileValue_filename, horse ? kHorseTexture : kRailTexture, true);
		SetFloat(icon, TraitX(), mapPos[0]);
		SetFloat(icon, TraitY(), mapPos[1]);
		SetFloat(icon, kTileValue_visible, 1.0f);
		return true;
	}

	static void Draw(UInt8* menu, TESWorldSpace* shown)
	{
		size_t used = 0;
		bool placed = true;
		for (UInt32 refID : s_rails)
			if (!(placed = Place(menu, shown, used, refID, false))) break;
		if (placed && s_horse) Place(menu, shown, used, s_horse, true);
		if (TESObjectREFR* horse = Ref(s_horse)) s_drawnHorsePos = horse->position;
		for (size_t i = used; i < s_icons.size(); ++i) SetFloat(s_icons[i], kTileValue_visible, 0.0f);
		s_used = used;
	}

	static bool HorseMoved()
	{
		TESObjectREFR* horse = Ref(s_horse);
		return horse && (fabsf(horse->position.x - s_drawnHorsePos.x) > 1.0f || fabsf(horse->position.y - s_drawnHorsePos.y) > 1.0f);
	}

	void Update()
	{
		UInt8* menu = *(UInt8**)kMapMenuSingleton;
		Tile* map = menu ? *(Tile**)(menu + 0x38) : nullptr;
		TESWorldSpace* shown = menu ? *(TESWorldSpace**)(menu + 0x10C) : nullptr;
		if (!map || !shown || s_xmlFailed) return;
		if (!LayerAlive(map)) {
			s_icons.clear();
			s_iconRefs.clear();
			s_iconHorse.clear();
			s_used = 0;
			s_drawnRevision = 0;
			s_layer = map->ReadXML(kLayerXml);
			if (!s_layer) {
				s_xmlFailed = true;
				Log("map icons: failed to read %s", kLayerXml);
				return;
			}
		}
		//0x79c380 projects with the world map's bounds and border only while that tab is current
		if (*(UInt32*)(menu + 0x80) != kWorldMapTab) return;
		if (HorseMoved()) ++s_revision;
		if (s_drawnRevision == s_revision && s_drawnWorld == shown) return;
		Draw(menu, shown);
		s_drawnRevision = s_revision;
		s_drawnWorld = shown;
	}

	static void TraceHover(UInt8* menu, size_t bestIcon, float best, float limit, float horseDist)
	{
		static void* lastPick = (void*)1;
		static size_t lastIcon = (size_t)-1;
		static bool lastNearHorse = false;
		void* pick = *(void**)(menu + 0xD4);
		bool nearHorse = horseDist < limit * 2;
		if (pick == lastPick && bestIcon == lastIcon && nearHorse == lastNearHorse) return;
		lastPick = pick;
		lastIcon = bestIcon;
		lastNearHorse = nearHorse;
		Log("map hover: engine pick %p best %d/%u (horse %u) dist %.1f limit %.1f horse dist %.1f",
			pick, bestIcon < s_used ? (int)bestIcon : -1, (UInt32)s_used,
			bestIcon < s_used && s_iconHorse[bestIcon] ? 1u : 0u, best, limit, horseDist);
	}

	//same pick as HighlightCenterMarker 0x799DC0, titles the cursor box +0x40 when no location is picked (+0xD4)
	static void Highlight(UInt8* menu)
	{
		Tile* box = *(Tile**)(menu + 0x40);
		Tile* map = *(Tile**)(menu + 0x84);
		if (!box || !map || map != *(Tile**)(menu + 0x38)) return;
		if (*(UInt32*)(menu + 0x80) != kWorldMapTab || !s_used || !LayerAlive(map)) return;
		float cx = GetFloat(box, kTileValue_x) + GetFloat(box, kTileValue_width) * 0.5f
			- GetFloat(map, kTileValue_x);
		float cy = GetFloat(box, kTileValue_y) + GetFloat(box, kTileValue_height) * 0.5f
			- GetFloat(map, kTileValue_y);
		float width = GetFloat(map, kTileValue_width), height = GetFloat(map, kTileValue_height);
		float limit = GetFloat(box, kTileValue_height) * 0.5f, best = limit;
		size_t bestIcon = s_used;
		float horseDist = 1e9f;
		for (size_t i = 0; i < s_used; ++i) {
			float dx = GetFloat(s_icons[i], TraitX()) * width - cx;
			float dy = GetFloat(s_icons[i], TraitY()) * height - cy;
			float dist = sqrtf(dx * dx + dy * dy);
			if (s_iconHorse[i]) horseDist = dist;
			if (dist < best) {
				best = dist;
				bestIcon = i;
			}
		}
		TraceHover(menu, bestIcon, best, limit, horseDist);
		if (*(Tile**)(menu + 0xD4)) return;
		TESObjectREFR* ref = bestIcon < s_used ? Ref(s_iconRefs[bestIcon]) : nullptr;
		if (!ref) return;
		static const UInt32 traitTitle = Tile::TraitNameToIDAdd("_Title");
		const char* name = s_iconHorse[bestIcon] ? HorseOwnership::DisplayName(ref) : HitchingRails::RailName(ref);
		if (s_iconHorse[bestIcon]) {
			static UInt32 loggedHorse = 0;
			if (loggedHorse != ref->refID) Log("map hover: horse %08X name '%s'", ref->refID, name ? name : "(null)");
			loggedHorse = ref->refID;
		}
		ThisCall<void>(0xA01350, box, traitTitle, name, true);
	}

	static CallDetour s_idleDetour;
	static CallDetour s_gamepadDetour;

	static void __fastcall HighlightFromIdle(UInt8* menu, void*)
	{
		((void(__thiscall*)(UInt8*))s_idleDetour.GetOverwrittenAddr())(menu);
		Highlight(menu);
	}

	static void __fastcall HighlightFromGamepad(UInt8* menu, void*)
	{
		((void(__thiscall*)(UInt8*))s_gamepadDetour.GetOverwrittenAddr())(menu);
		Highlight(menu);
	}

	void InitHooks()
	{
		//MapMenu::DoIdle and DoGamepad calls into HighlightCenterMarker
		bool idle = s_idleDetour.ReplaceCall(0x79A46B, (UInt32)HighlightFromIdle);
		bool pad = s_gamepadDetour.ReplaceCall(0x799A5B, (UInt32)HighlightFromGamepad);
		Log("map icons: highlight hooks idle %u gamepad %u", idle ? 1u : 0u, pad ? 1u : 0u);
	}
}
