#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/PluginAPI.h"
#include "HitchingRails.h"
#include "MapIcons.h"
#include "HudApi.h"
#include "SceneApi.h"
#include "ReferenceMoveApi.h"
#include "RideNavigationAccess.h"
#include "SceneQueries.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cfloat>
#include <set>
#include <vector>

namespace Drivables::HitchingRails
{
	constexpr UInt32 kRecordType = 'DHRV';
	constexpr UInt32 kRecordVersion = 1;
	constexpr float kDiscoverRadius = 1500.0f;
	constexpr float kPollSeconds = 1.0f;
	//the rail's end posts stand this far either side of its centre, along its own x axis
	constexpr float kPostOffset = 120.0f;
	constexpr float kPostSink = 2.0f;
	constexpr float kSettleTolerance = 1.0f;

	static std::vector<UInt32> s_rails;
	static bool s_railsResolved = false;
	static std::set<UInt32> s_visited;
	static std::set<UInt32> s_settled;
	static float s_poll = 0;

	static void ResolveRails()
	{
		if (s_railsResolved) return;
		s_railsResolved = true;
		TESForm* list = ((TESForm * (__cdecl*)(const char*))0x483A00)("DrvHorseHitchingRails");
		if (list && list->typeID == kFormType_BGSListForm)
			for (auto it = ((BGSListForm*)list)->list.Begin(); (bool)it; ++it) {
				TESForm* form = it.Get();
				if (form && form->GetIsReference()) s_rails.push_back(form->refID);
			}
		Log("rails: %u hitching rails listed", (UInt32)s_rails.size());
	}

	static TESObjectREFR* Rail(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		TESObjectREFR* rail = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return rail && rail->IsPersistent() && !rail->IsDeleted() ? rail : nullptr;
	}

	const char* RailName(TESObjectREFR* rail)
	{
		TESForm* base = rail ? rail->baseForm : nullptr;
		const char* name = base && base->typeID == kFormType_TESObjectACTI
			? ((TESObjectACTI*)base)->fullName.name.m_data : nullptr;
		return name && name[0] ? name : "Hitching Post";
	}

	void Reset()
	{
		MapIcons::ClearRails();
		s_settled.clear();
		s_poll = 0;
	}

	void PrepareLoad()
	{
		Reset();
		s_visited.clear();
	}

	static bool Near(PlayerCharacter* player, TESObjectREFR* rail)
	{
		TESObjectCELL* playerCell = player->parentCell;
		TESObjectCELL* railCell = rail->parentCell;
		if (!playerCell || !railCell || playerCell->IsInterior() || railCell->IsInterior()
			|| playerCell->worldSpace != railCell->worldSpace)
			return false;
		float dx = rail->position.x - player->position.x;
		float dy = rail->position.y - player->position.y;
		return dx * dx + dy * dy <= kDiscoverRadius * kDiscoverRadius;
	}

	//navmesh and terrain heights only approximate the collision a rail stands on, and a
	//rail across a slope floats at one end, so it settles on the lower of its two posts
	static void Settle(PlayerCharacter* player, TESObjectREFR* rail)
	{
		if (!rail->GetRefNiNode() || !rail->parentCell || !rail->parentCell->IsAttached()) return;
		s_settled.insert(rail->refID);
		UInt32 filter = 0;
		((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(player, &filter);
		filter = (filter & 0xFFFF0000) | 37;
		float ax = cosf(rail->rotation.z) * kPostOffset;
		float ay = -sinf(rail->rotation.z) * kPostOffset;
		float lowest = FLT_MAX;
		for (float side : { -1.0f, 1.0f }) {
			float ground = 0;
			if (!SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				{ { rail->position.x + ax * side, rail->position.y + ay * side, rail->position.z + 60.0f },
					filter, rail, player }, { &ground })
				|| !std::isfinite(ground)) {
				Log("rails: %08X post ground not found, left as authored", rail->refID);
				return;
			}
			if (ground < lowest) lowest = ground;
		}
		float rise = lowest - kPostSink - rail->position.z;
		if (fabsf(rise) <= kSettleTolerance) return;
		const UInt32 refID = rail->refID;
		MoveToRef(rail, rail, 0, 0, rise);
		Log("rails: settled %08X by %.1f to z %.1f", refID, rise, lowest - kPostSink);
	}

	void Update(float dt, bool gameplay)
	{
		if (!gameplay || !std::isfinite(dt) || dt <= 0) return;
		s_poll += dt;
		if (s_poll < kPollSeconds) return;
		s_poll = 0;
		ResolveRails();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return;
		for (UInt32 refID : s_rails) {
			TESObjectREFR* rail = Rail(refID);
			if (!rail) continue;
			if (!s_settled.count(refID)) Settle(player, rail);
			rail = Rail(refID);
			if (!rail) continue;
			if (!s_visited.count(refID) && Near(player, rail)) {
				s_visited.insert(refID);
				char message[96];
				snprintf(message, sizeof(message), "%s marked on your map.", RailName(rail));
				CornerMessage(message);
				Log("rails: visited %08X %s", refID, RailName(rail));
			}
			if (s_visited.count(refID)) MapIcons::ShowRail(refID);
		}
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_visited.empty() || !ser->OpenRecord(kRecordType, kRecordVersion)) return;
		ser->WriteRecord32((UInt32)s_visited.size());
		for (UInt32 refID : s_visited) ser->WriteRecord32(refID);
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version != kRecordVersion || length < sizeof(UInt32)) return;
		UInt32 count = ser->ReadRecord32();
		if (count > (length - sizeof(UInt32)) / sizeof(UInt32)) {
			Log("rails: truncated visited record");
			return;
		}
		for (UInt32 i = 0; i < count; i++) {
			UInt32 saved = ser->ReadRecord32(), refID = 0;
			if (!ser->ResolveRefID(saved, &refID)) continue;
			s_visited.insert(refID);
			MapIcons::ShowRail(refID);
		}
		Log("rails: loaded %u visited rails", (UInt32)s_visited.size());
	}
}
