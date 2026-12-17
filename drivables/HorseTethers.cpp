#include "audio/ContextActionAudio.h"
#include "nvse/GameAPI.h"
#include "Hints.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/PluginAPI.h"
#include "HorseTethers.h"
#include "HorseTetherRest.h"
#include "HorseCamp.h"
#include "HorseIdlePolicy.h"
#include "HorseSocial.h"
#include "HorseVoice.h"
#include "HorseAppearance.h"
#include "HorseMount.h"
#include "VehicleProfiles.h"
#include "MountNoun.h"
#include "CompanionMounts.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "Log.h"
#include <map>
#include <cmath>
#include <cfloat>

namespace Drivables
{
	bool IsLivingMountActor(TESObjectREFR* refr);
	bool HorsePettingActive(UInt32 refID);
	void SetVehicleLifeState(Actor* horse, UInt32 state);
	void TeleportActor(Actor* actor, const NiVector3& pos);
	void PlayOneShotVol(const char* file, float vol, const NiVector3* at);
	void CornerMessage(const char* message);
}

namespace Drivables::HorseTethers
{
	constexpr UInt32 kHorseTetherRecordVersion = 1;
	constexpr UInt32 kHorseTetherRecordEntrySize = sizeof(UInt32) * 2 + sizeof(UInt8);
	static_assert(kHorseTetherRecordEntrySize == 9);

	struct TetheredHorse
	{
		UInt32 postRefID = 0;
		UInt8 savedLifeState = 0;
		UInt8 unresolvedPasses = 0;
		bool positioned = false;
		bool idleScheduled = false;
		bool idleRequested = false;
		bool nodesMissingLogged = false;
		float anchorAlong = 0;
		float postSide = 1.0f;
		float idleTimer = 0;
		UInt32 idleCycle = 0;
		UInt32 idleSerial = 0;
		NiNode* sceneRoot = nullptr;
		NiAVObject* leadShape = nullptr;
		NiAVObject* leadHead = nullptr;
		NiAVObject* leadMiddle = nullptr;
		NiAVObject* leadEnd = nullptr;
	};
	struct PendingHorseTether
	{
		UInt32 horseRefID = 0;
		UInt32 postRefID = 0;
		UInt8 savedLifeState = 0;
	};
	static std::map<UInt32, TetheredHorse> s_tetheredHorses;
	static std::map<UInt32, TetheredHorse> s_tetherLoadSnapshot;
	static PendingHorseTether s_pendingHorseTether;
	static bool s_tetherLoadAttempt = false;
	static float s_tetherReconcileTimer = 0;
	static UInt32 s_hitchingPostBaseFormID = 0;
	static UInt32 s_hitchingPostBases[16] = {};
	static UInt32 s_hitchingPostBaseCount = 0;
	static bool s_hitchingPostBaseResolved = false;
	constexpr float kHitchingPostTetherRange = 384.0f;
	constexpr float kHitchingPostHorseDistance = 130.0f;
	constexpr float kHitchingPostRailHeight = 60.65f;

	void Init()
	{
		if (s_hitchingPostBaseResolved) return;
		DataHandler* data = DataHandler::GetSingleton();
		if (!data) return;
		s_hitchingPostBaseResolved = true;
		//0x483A00 = console editor-id lookup
		TESForm* candidate = ((TESForm*(__cdecl*)(const char*))0x483A00)("DrvHorseHitchingPost");
		if (candidate && candidate->typeID == kFormType_TESObjectACTI)
			s_hitchingPostBaseFormID = candidate->refID;
		//named rails share the post model, each with its own base so it carries its own name
		TESForm* list = ((TESForm*(__cdecl*)(const char*))0x483A00)("DrvHorseHitchingPostBases");
		if (list && list->typeID == kFormType_BGSListForm)
			for (auto it = ((BGSListForm*)list)->list.Begin(); (bool)it; ++it) {
				TESForm* base = it.Get();
				if (base && base->typeID == kFormType_TESObjectACTI && s_hitchingPostBaseCount < 16)
					s_hitchingPostBases[s_hitchingPostBaseCount++] = base->refID;
			}
		Log("tether: hitching post base %08X, %u named rail bases", s_hitchingPostBaseFormID,
			s_hitchingPostBaseCount);
	}

	static bool IsHitchingPostBase(TESForm* base)
	{
		if (!base) return false;
		if (s_hitchingPostBaseFormID && base->refID == s_hitchingPostBaseFormID) return true;
		for (UInt32 i = 0; i < s_hitchingPostBaseCount; i++)
			if (base->refID == s_hitchingPostBases[i]) return true;
		return false;
	}

	bool IsPost(TESObjectREFR* refr)
	{
		return refr && !refr->IsDeleted() && !refr->GetDisabled()
			&& IsHitchingPostBase(refr->baseForm);
	}

	TESObjectREFR* NearestPost(Actor* horse)
	{
		TESObjectCELL* base = horse ? horse->parentCell : nullptr;
		if (!base) return nullptr;
		float bestDistanceSq = kHitchingPostTetherRange * kHitchingPostTetherRange;
		UInt32 bestRefID = 0;
		auto scanCell = [&](TESObjectCELL* cell) {
			//xnvse's wrapper needs the LightCS sdk object this plugin does not link
			((void(__thiscall*)(TESObjectCELL*))0x541AC0)(cell);
			for (auto it = cell->objectList.Begin(); (bool)it; ++it) {
				TESObjectREFR* post = it.Get();
				if (!IsPost(post) || post->GetDisabled()) continue;
				float dx = post->position.x - horse->position.x;
				float dy = post->position.y - horse->position.y;
				float dz = post->position.z - horse->position.z;
				float distanceSq = dx * dx + dy * dy + dz * dz;
				if (!std::isfinite(distanceSq) || distanceSq > bestDistanceSq) continue;
				bestDistanceSq = distanceSq;
				bestRefID = post->refID;
			}
			((void(__thiscall*)(TESObjectCELL*))0x541AE0)(cell);
		};
		scanCell(base);
		TES* tes = TES::GetSingleton();
		GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
		if (!base->IsInterior() && grid && grid->gridCells) {
			UInt32 count = grid->gridSize * grid->gridSize;
			for (UInt32 index = 0; index < count; index++) {
				TESObjectCELL* cell = grid->gridCells[index];
				if (cell && cell != base) scanCell(cell);
			}
		}
		TESForm* form = bestRefID ? LookupForm(bestRefID) : nullptr;
		TESObjectREFR* post = form && form->typeID == kFormType_TESObjectREFR
			? (TESObjectREFR*)form : nullptr;
		if (!IsPost(post) || post->GetDisabled()) return nullptr;
		float dx = post->position.x - horse->position.x;
		float dy = post->position.y - horse->position.y;
		float dz = post->position.z - horse->position.z;
		float distanceSq = dx * dx + dy * dy + dz * dz;
		return std::isfinite(distanceSq) && distanceSq
			<= kHitchingPostTetherRange * kHitchingPostTetherRange ? post : nullptr;
	}

	static bool ValidHorseTetherLifeState(UInt8 state)
	{
		return state == Actor::kLifeState_Alive;
	}

	static Actor* ResolveTetheredHorse(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->IsActor() ? (Actor*)form : nullptr;
	}

	static TESObjectREFR* ResolveTetherPost(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->typeID == kFormType_TESObjectREFR
			? (TESObjectREFR*)form : nullptr;
	}

	static NiAVObject* FindNode(NiNode* root, const char* name)
	{
		return root
			? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
					  kAddr_GetObjectByName)((UInt8*)root, name)
			: nullptr;
	}

	static void SetTetherLeadHidden(Actor* horse, bool hidden)
	{
		NiNode* root = horse ? horse->GetRefNiNode() : nullptr;
		NiAVObject* lead = FindNode(root, "Tether Lead");
		if (!lead || !lead->GetTriShape()) return;
		bool current = (lead->m_flags & NiAVObject::kNiFlag_Hidden) != 0;
		if (current == hidden) return;
		lead->SetHidden(hidden);
		UpdateSceneObject((UInt8*)lead);
	}

	static void ResetTetherPresentation(TetheredHorse& row)
	{
		row.positioned = false;
		row.idleScheduled = false;
		row.idleRequested = false;
		row.nodesMissingLogged = false;
		row.anchorAlong = 0;
		row.postSide = 1.0f;
		row.idleTimer = 0;
		row.idleCycle = 0;
		row.sceneRoot = nullptr;
		row.leadShape = nullptr;
		row.leadHead = nullptr;
		row.leadMiddle = nullptr;
		row.leadEnd = nullptr;
	}

	static void ClearTetherPresentation(Actor* horse, TetheredHorse& row)
	{
		if (horse) {
			SetTetherLeadHidden(horse, true);
			HorseAppearance::SetTetherBridle(horse, false);
			HorseMount::StopTetherIdle(horse);
		}
		ResetTetherPresentation(row);
	}

	static void ResetTetherSnapshotPresentation()
	{
		for (auto& row : s_tetherLoadSnapshot)
			ResetTetherPresentation(row.second);
	}

	static NiVector3 TetherPostAnchor(TESObjectREFR* post,
		const TetheredHorse& row)
	{
		float c = cosf(post->rotation.z);
		float s = sinf(post->rotation.z);
		return {
			post->position.x + c * row.anchorAlong,
			post->position.y + s * row.anchorAlong,
			post->position.z + kHitchingPostRailHeight
		};
	}

	static bool TetherBayOccupied(UInt32 postRefID, UInt32 horseRefID,
		float along, float side)
	{
		for (auto& entry : s_tetheredHorses) {
			const TetheredHorse& row = entry.second;
			if (entry.first != horseRefID && row.postRefID == postRefID
				&& row.positioned && fabsf(row.anchorAlong - along) < 1.0f
				&& row.postSide == side)
				return true;
		}
		return false;
	}

	static void PositionTetheredHorse(Actor* horse, TESObjectREFR* post,
		TetheredHorse& row, const SceneQueries::Context& context)
	{
		if (!horse || !post || row.positioned
			|| !horse->GetRefNiNode() || !post->GetRefNiNode()) return;
		float c = cosf(post->rotation.z);
		float s = sinf(post->rotation.z);
		static const float slots[3] = { -66.0f, 0, 66.0f };
		static const float sides[2] = { -1.0f, 1.0f };
		float slot = 0;
		float side = 1.0f;
		float bestDistanceSq = FLT_MAX;
		for (UInt32 sideIndex = 0; sideIndex < 2; sideIndex++)
			for (UInt32 slotIndex = 0; slotIndex < 3; slotIndex++) {
				float candidateSide = sides[sideIndex];
				float candidateSlot = slots[slotIndex];
				if (TetherBayOccupied(post->refID, horse->refID,
					candidateSlot, candidateSide))
					continue;
				float x = post->position.x + c * candidateSlot
					- s * candidateSide * kHitchingPostHorseDistance;
				float y = post->position.y + s * candidateSlot
					+ c * candidateSide * kHitchingPostHorseDistance;
				float dx = horse->position.x - x;
				float dy = horse->position.y - y;
				float distanceSq = dx * dx + dy * dy;
				if (distanceSq < bestDistanceSq) {
					bestDistanceSq = distanceSq;
					slot = candidateSlot;
					side = candidateSide;
				}
			}
		if (bestDistanceSq == FLT_MAX) {
			Log("tether: post %08X has no free bay for horse %08X",
				post->refID, horse->refID);
			return;
		}
		row.anchorAlong = slot;
		row.postSide = side;
		NiVector3 position = {
			post->position.x + c * slot - s * side * kHitchingPostHorseDistance,
			post->position.y + s * slot + c * side * kHitchingPostHorseDistance,
			horse->position.z
		};
		UInt32 filterInfo = 0;
		((UInt32*(__thiscall*)(Actor*, UInt32*))0x931ED0)(
			horse, &filterInfo);
		filterInfo = (filterInfo & 0xFFFF0000) | 37;
		float groundZ = 0;
		if (SceneQueries::ProbeGroundSelected(context,
			{ { position.x, position.y, horse->position.z + 150.0f }, filterInfo, horse, post },
			{ &groundZ })
			&& groundZ > horse->position.z - 400.0f
			&& groundZ < horse->position.z + 200.0f)
			position.z = groundZ + 4.0f;
		float forwardX = s * side;
		float forwardY = -c * side;
		float heading = atan2f(forwardX, forwardY);
		SetAngleZ(horse, 0, 0, heading);
		TeleportActor(horse, position);
		row.positioned = true;
		Log("tether: positioned horse %08X slot %.0f side %.0f at %.1f/%.1f/%.1f heading %.1f",
			horse->refID, slot, side, position.x, position.y, position.z,
			heading * 57.2957795f);
	}

	static bool SetTetherNodeWorld(NiAVObject* node, const NiVector3& target)
	{
		NiAVObject* parent = node ? node->m_parent : nullptr;
		if (!parent) return false;
		NiVector3 delta = {
			target.x - parent->m_transformWorld.translate.x,
			target.y - parent->m_transformWorld.translate.y,
			target.z - parent->m_transformWorld.translate.z
		};
		node->m_transformLocal.translate = WorldDeltaToLocal(parent, delta);
		UpdateSceneObject((UInt8*)node);
		return true;
	}

	static bool AcquireTetherLeadNodes(Actor* horse, TESObjectREFR* post,
		TetheredHorse& row)
	{
		NiNode* root = horse ? horse->GetRefNiNode() : nullptr;
		if (!root || !post || !post->GetRefNiNode()) {
			if (root) SetTetherLeadHidden(horse, true);
			row.sceneRoot = nullptr;
			row.leadShape = nullptr;
			row.leadHead = nullptr;
			row.leadMiddle = nullptr;
			row.leadEnd = nullptr;
			return false;
		}
		bool rootChanged = root != row.sceneRoot;
		row.sceneRoot = root;
		auto find = [root](const char* name) {
			return FindNode(root, name);
		};
		row.leadShape = find("Tether Lead");
		row.leadHead = find("Reins_Bn_Head_L");
		row.leadMiddle = find("Reins_Bn_Neck_L");
		row.leadEnd = find("Reins_Bn_Hand_L");
		if (rootChanged) row.nodesMissingLogged = false;
		bool ready = row.leadShape && row.leadShape->GetTriShape()
			&& row.leadHead && row.leadMiddle && row.leadEnd;
		if (!ready) {
			SetTetherLeadHidden(horse, true);
			if (!row.nodesMissingLogged) {
				row.nodesMissingLogged = true;
				Log("tether: horse %08X lead nodes unavailable", horse->refID);
			}
			return false;
		}
		row.nodesMissingLogged = false;
		return true;
	}

	static void UpdateTetherLead(Actor* horse, TESObjectREFR* post,
		TetheredHorse& row)
	{
		if (!AcquireTetherLeadNodes(horse, post, row)) return;
		HorseAppearance::SetTetherBridle(horse, true);
		NiVector3 head = row.leadHead->m_transformWorld.translate;
		NiVector3 anchor = TetherPostAnchor(post, row);
		NiVector3 middle = {
			head.x + (anchor.x - head.x) * 0.52f,
			head.y + (anchor.y - head.y) * 0.52f,
			head.z + (anchor.z - head.z) * 0.52f - 6.0f
		};
		if (!SetTetherNodeWorld(row.leadMiddle, middle)
			|| !SetTetherNodeWorld(row.leadEnd, anchor)) {
			SetTetherLeadHidden(horse, true);
			return;
		}
		SetTetherLeadHidden(horse, false);
	}

	static float TetherIdleDelay(UInt32 refID, UInt32 cycle, bool first)
	{
		if (HorseCamp::Applies(refID)) return HorseCamp::Delay(refID, cycle, first);
		UInt32 value = refID ^ (cycle + 1) * 0x9E3779B9u;
		value ^= value >> 16;
		float unit = (float)(value & 0xFFFF) / 65535.0f;
		return first ? 1.5f + unit * 2.5f : 6.0f + unit * 7.0f;
	}

	static UInt32 TetherIdleVariation(UInt32 refID, UInt32 cycle)
	{
		if (HorseCamp::Applies(refID)) return HorseCamp::Select(refID, cycle, HorseIdlePolicy::kNoClip);
		UInt32 count = HorseMount::TetherIdleCount();
		if (!count) return 0;
		//head shake, look, look opposite, step, eat, drink, hop, sleep. sleep is the rare one
		static const UInt8 kWeights[8] = { 3, 3, 3, 2, 3, 2, 1, 1 };
		if (count > 8) count = 8;
		UInt32 total = 0;
		for (UInt32 i = 0; i < count; i++) total += kWeights[i];
		UInt32 value = refID * 1664525u + (cycle + 1) * 1013904223u;
		UInt32 pick = (value ^ (value >> 16)) % total;
		for (UInt32 i = 0; i < count; i++) {
			if (pick < kWeights[i]) return i;
			pick -= kWeights[i];
		}
		return 0;
	}

	static void UpdateTetheredHorsePresentations(float dt, const SceneQueries::Context& context)
	{
		static UInt32 serial = 0;
		auto it = s_tetheredHorses.begin();
		auto remaining = s_tetheredHorses.size();
		while (it != s_tetheredHorses.end() && remaining--) {
			UInt32 id = it->first;
			TetheredHorse& row = (it++)->second;
			Actor* horse = ResolveTetheredHorse(id);
			TESObjectREFR* post = ResolveTetherPost(row.postRefID);
			if (!horse || horse->IsDeleted() || horse->GetDead()
				|| !IsPost(post)) continue;
			PositionTetheredHorse(horse, post, row, context);
			UpdateTetherLead(horse, post, row);
			if (!horse->GetRefNiNode()) continue;
			if (HorseSocial::Busy(horse->refID)) {
				bool stop = row.idleRequested;
				row.idleRequested = false;
				row.idleTimer = TetherIdleDelay(horse->refID, row.idleCycle, true);
				if (stop) { HorseMount::StopTetherIdle(horse); return; }
				continue;
			}
			if (HorseMount::FeedIdleActive(horse) || HorsePettingActive(id)) continue;
			if (!row.idleScheduled) {
				row.idleScheduled = true;
				row.idleTimer = TetherIdleDelay(horse->refID, row.idleCycle, true);
			}
			if (row.idleRequested) {
				row.idleTimer -= dt;
				if (row.idleTimer > 0 && HorseMount::TetherIdleActive(horse))
					continue;
				row.idleRequested = false;
				row.idleTimer = TetherIdleDelay(id, row.idleCycle, false);
				HorseMount::StopTetherIdle(horse);
				it = s_tetheredHorses.upper_bound(id);
				continue;
			}
			row.idleTimer -= dt;
			if (row.idleTimer > 0) continue;
			UInt32 variation = TetherIdleVariation(horse->refID, row.idleCycle);
			UInt32 request = row.idleSerial = ++serial;
			bool played = HorseMount::PlayTetherIdle(horse, variation);
			auto found = s_tetheredHorses.find(id);
			if (found == s_tetheredHorses.end() || found->second.idleSerial != request || ResolveTetheredHorse(id) != horse) {
				it = s_tetheredHorses.upper_bound(id);
				continue;
			}
			auto& current = found->second;
			if (played) {
				current.idleRequested = true;
				current.idleTimer = HorseMount::TetherIdleSeconds(variation) + 0.5f;
				current.idleCycle++;
				char voiced[260];
				if (variation == 0)
					PlayOneShotVol(
						HorseVoice::Route(horse, "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\head_shake.wav", voiced, true),
						0.85f, &horse->position);
				else if (variation == 1 || variation == 2)
					PlayOneShotVol(
						HorseVoice::Route(horse, "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\nose.wav", voiced, true),
						0.65f, &horse->position);
			} else current.idleTimer = 0.5f;
			it = s_tetheredHorses.upper_bound(id);
		}
	}

	static void RestoreTetheredHorse(UInt32 horseRefID, UInt8 state)
	{
		TESForm* form = LookupForm(horseRefID);
		Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		if (horse && !horse->IsDeleted() && !horse->GetDead()
			&& ValidHorseTetherLifeState(state))
			SetVehicleLifeState(horse, state);
	}

	static void ReleaseAllHorseTethers()
	{
		std::map<UInt32, TetheredHorse> rows;
		rows.swap(s_tetheredHorses);
		for (auto& row : rows) {
			ClearTetherPresentation(ResolveTetheredHorse(row.first), row.second);
			RestoreTetheredHorse(row.first, row.second.savedLifeState);
		}
	}

	void Reconcile()
	{
		for (auto it = s_tetheredHorses.begin(); it != s_tetheredHorses.end();) {
			TESForm* horseForm = LookupForm(it->first);
			if (horseForm && !horseForm->IsActor()) {
				it = s_tetheredHorses.erase(it);
				continue;
			}
			Actor* horse = horseForm && horseForm->IsActor() ? (Actor*)horseForm : nullptr;
			if (horse && (horse->IsDeleted() || horse->GetDead())) {
				ClearTetherPresentation(horse, it->second);
				it = s_tetheredHorses.erase(it);
				continue;
			}
			if (horse && !IsLivingMountActor(horse)) {
				ClearTetherPresentation(horse, it->second);
				RestoreTetheredHorse(it->first, it->second.savedLifeState);
				it = s_tetheredHorses.erase(it);
				continue;
			}
			TESForm* postForm = it->second.postRefID
				? LookupForm(it->second.postRefID) : nullptr;
			if (it->second.postRefID && !postForm) {
				if (horse && horse->GetRefNiNode()
					&& ++it->second.unresolvedPasses >= 5) {
					Log("tether: post %08X unresolved, releasing horse %08X",
						it->second.postRefID, it->first);
					ClearTetherPresentation(horse, it->second);
					RestoreTetheredHorse(it->first, it->second.savedLifeState);
					it = s_tetheredHorses.erase(it);
					continue;
				}
				++it;
				continue;
			}
			it->second.unresolvedPasses = 0;
			bool invalidPost = !it->second.postRefID || (postForm
				&& (postForm->typeID != kFormType_TESObjectREFR
					|| !IsPost((TESObjectREFR*)postForm)));
			if (invalidPost) {
				if (!horse) {
					++it;
					continue;
				}
				ClearTetherPresentation(horse, it->second);
				RestoreTetheredHorse(it->first, it->second.savedLifeState);
				it = s_tetheredHorses.erase(it);
				continue;
			}
			if (horse && horse->parentCell
				&& horse->lifeState != Actor::kLifeState_Restrained)
				SetVehicleLifeState(horse, Actor::kLifeState_Restrained);
			++it;
		}
	}

	void OnWorldReset(bool loadingSave)
	{
		s_pendingHorseTether = PendingHorseTether();
		s_tetherReconcileTimer = 0;
		if (loadingSave) {
			if (!s_tetherLoadAttempt) {
				s_tetherLoadSnapshot = s_tetheredHorses;
				ResetTetherSnapshotPresentation();
				s_tetherLoadAttempt = true;
				ReleaseAllHorseTethers();
			}
			else s_tetheredHorses.clear();
		}
		else {
			ReleaseAllHorseTethers();
			s_tetherLoadSnapshot.clear();
			s_tetherLoadAttempt = false;
		}
	}

	bool Contains(UInt32 horseRefID)
	{
		return horseRefID && s_tetheredHorses.find(horseRefID) != s_tetheredHorses.end();
	}

	UInt32 ListTethered(UInt32* out, UInt32 capacity)
	{
		if (!out || !capacity) return 0;
		UInt32 count = 0;
		for (const auto& entry : s_tetheredHorses) {
			if (count >= capacity) break;
			out[count++] = entry.first;
		}
		return count;
	}

	bool Attach(UInt32 horseRefID, UInt32 postRefID,
		bool (*isDriving)(UInt32), const SceneQueries::Context& context)
	{
		Actor* horse = ResolveTetheredHorse(horseRefID);
		TESObjectREFR* post = ResolveTetherPost(postRefID);
		if (!horse || horse->IsDeleted() || horse->GetDead() || !IsLivingMountActor(horse)
			|| !IsPost(post) || isDriving(horseRefID))
			return false;
		auto found = s_tetheredHorses.find(horseRefID);
		if (found != s_tetheredHorses.end())
			return found->second.postRefID == postRefID;
		UInt32 occupied = 0;
		for (auto& entry : s_tetheredHorses)
			if (entry.second.postRefID == postRefID) occupied++;
		UInt32 capacity = s_pendingHorseTether.postRefID == postRefID ? 5 : 6;
		if (occupied >= capacity) return false;
		TetheredHorse row;
		row.postRefID = postRefID;
		row.savedLifeState = Actor::kLifeState_Alive;
		HorseTetherRest::BeginHitch(horseRefID);
		s_tetheredHorses[horseRefID] = row;
		PositionTetheredHorse(horse, post, s_tetheredHorses[horseRefID], context);
		horse = ResolveTetheredHorse(horseRefID);
		post = ResolveTetherPost(postRefID);
		found = s_tetheredHorses.find(horseRefID);
		if (!horse || horse->IsDeleted() || horse->GetDead() || !IsPost(post)
			|| found == s_tetheredHorses.end()) {
			s_tetheredHorses.erase(horseRefID);
			return false;
		}
		SetVehicleLifeState(horse, Actor::kLifeState_Restrained);
		horse = ResolveTetheredHorse(horseRefID);
		post = ResolveTetherPost(postRefID);
		found = s_tetheredHorses.find(horseRefID);
		if (!horse || !IsPost(post) || found == s_tetheredHorses.end()) {
			s_tetheredHorses.erase(horseRefID);
			return false;
		}
		UpdateTetherLead(horse, post, found->second);
		return true;
	}

	bool ReleaseRide(UInt32 horseRefID)
	{
		auto row = s_tetheredHorses.extract(horseRefID);
		if (row.empty()) return false;
		Actor* horse = ResolveTetheredHorse(horseRefID);
		ClearTetherPresentation(horse, row.mapped());
		if (ResolveTetheredHorse(horseRefID) != horse || Contains(horseRefID)) return false;
		if (horse && !horse->IsDeleted() && !horse->GetDead())
			SetVehicleLifeState(horse, row.mapped().savedLifeState);
		return true;
	}

	bool Release(Actor* horse)
	{
		if (!horse) return false;
		auto found = s_tetheredHorses.find(horse->refID);
		if (found == s_tetheredHorses.end()) return false;
		UInt32 horseRefID = horse->refID;
		UInt32 postRefID = found->second.postRefID;
		TESObjectREFR* post = ResolveTetherPost(postRefID);
		NiVector3 soundAt = post ? post->position : horse->position;
		char untethered[64];
		const char* message = MountNoun::Expand("{Mount} untethered.", MountNounOf(horse), untethered);
		if (!ReleaseRide(horseRefID)) return false;
		ContextActionAudio::PlayAt(soundAt, ContextActionAudio::Cue::Untether);
		CornerMessage(message);
		Log("tether: released horse %08X", horseRefID);
		CompanionMounts::LeaderUntethered(horseRefID, postRefID);
		return true;
	}

	bool HasLeadRope(TESObjectREFR* mount)
	{
		NiNode* root = mount ? mount->GetRefNiNode() : nullptr;
		NiAVObject* shape = FindNode(root, "Tether Lead");
		return shape && shape->GetTriShape() && FindNode(root, "Reins_Bn_Head_L")
			&& FindNode(root, "Reins_Bn_Neck_L") && FindNode(root, "Reins_Bn_Hand_L");
	}

	bool UpdateLeadRope(Actor* horse, const NiVector3& anchor, float sag)
	{
		if (!horse || horse->IsDeleted() || horse->GetDead() || Contains(horse->refID))
			return false;
		NiNode* root = horse->GetRefNiNode();
		if (!root) return false;
		NiAVObject* shape = FindNode(root, "Tether Lead");
		NiAVObject* headNode = FindNode(root, "Reins_Bn_Head_L");
		NiAVObject* middleNode = FindNode(root, "Reins_Bn_Neck_L");
		NiAVObject* endNode = FindNode(root, "Reins_Bn_Hand_L");
		if (!shape || !shape->GetTriShape() || !headNode || !middleNode || !endNode) {
			SetTetherLeadHidden(horse, true);
			return false;
		}
		HorseAppearance::SetTetherBridle(horse, true);
		NiVector3 head = headNode->m_transformWorld.translate;
		NiVector3 middle = {
			head.x + (anchor.x - head.x) * 0.52f,
			head.y + (anchor.y - head.y) * 0.52f,
			head.z + (anchor.z - head.z) * 0.52f - sag};
		if (!SetTetherNodeWorld(middleNode, middle)
			|| !SetTetherNodeWorld(endNode, anchor)) {
			SetTetherLeadHidden(horse, true);
			return false;
		}
		SetTetherLeadHidden(horse, false);
		return true;
	}

	void ClearLeadRope(Actor* horse)
	{
		if (!horse || Contains(horse->refID)) return;
		SetTetherLeadHidden(horse, true);
		HorseAppearance::SetTetherBridle(horse, false);
	}

	void Forget(UInt32 refID)
	{
		if (s_pendingHorseTether.horseRefID == refID
			|| s_pendingHorseTether.postRefID == refID)
			s_pendingHorseTether = PendingHorseTether();
		auto horseRow = s_tetheredHorses.find(refID);
		if (horseRow != s_tetheredHorses.end()) {
			ClearTetherPresentation(ResolveTetheredHorse(refID), horseRow->second);
			s_tetheredHorses.erase(horseRow);
		}
		for (auto it = s_tetheredHorses.begin(); it != s_tetheredHorses.end();) {
			if (it->second.postRefID != refID) {
				++it;
				continue;
			}
			TESForm* horseForm = LookupForm(it->first);
			if (!horseForm) {
				it->second.postRefID = 0;
				++it;
				continue;
			}
			UInt32 horseRefID = it->first;
			UInt8 state = it->second.savedLifeState;
			Actor* horse = horseForm->IsActor() ? (Actor*)horseForm : nullptr;
			ClearTetherPresentation(horse, it->second);
			it = s_tetheredHorses.erase(it);
			if (horseForm->IsActor() && !((Actor*)horseForm)->IsDeleted())
				RestoreTetheredHorse(horseRefID, state);
		}
	}

	void CompletePending(Actor* horse, UInt32 horseRefID,
		const SceneQueries::Context& context)
	{
		if (!s_pendingHorseTether.horseRefID) return;
		PendingHorseTether pending = s_pendingHorseTether;
		s_pendingHorseTether = PendingHorseTether();
		if (!horse || horse->IsDeleted() || horse->GetDead()
			|| pending.horseRefID != horseRefID) {
			Log("tether: cancelled horse %08X at teardown %08X", pending.horseRefID,
				horseRefID);
			return;
		}
		TESForm* postForm = LookupForm(pending.postRefID);
		TESObjectREFR* post = postForm && postForm->typeID == kFormType_TESObjectREFR
			? (TESObjectREFR*)postForm : nullptr;
		if (!IsPost(post)) {
			Log("tether: cancelled horse %08X, post %08X unavailable", horseRefID,
				pending.postRefID);
			return;
		}
		TetheredHorse row;
		row.postRefID = pending.postRefID;
		row.savedLifeState = pending.savedLifeState;
		HorseTetherRest::BeginHitch(horseRefID);
		s_tetheredHorses[horseRefID] = row;
		TetheredHorse& stored = s_tetheredHorses[horseRefID];
		PositionTetheredHorse(horse, post, stored, context);
		SetVehicleLifeState(horse, Actor::kLifeState_Restrained);
		UpdateTetherLead(horse, post, stored);
		PlayOneShotVol("Data\\Sound\\fx\\drivables\\hap_horse\\tether.wav",
			1.0f, &post->position);
		char tethered[64];
		CornerMessage(MountNoun::Expand("{Mount} tethered.", MountNounOf(horse), tethered));
		Log("tether: horse %08X secured at post %08X", horseRefID, pending.postRefID);
	}

	bool QueuePending(Actor* horse, TESObjectREFR* post)
	{
		UInt32 occupied = 0;
		for (auto& entry : s_tetheredHorses)
			if (entry.second.postRefID == post->refID && entry.first != horse->refID)
				occupied++;
		if (occupied >= 6) {
			CornerMessage("This hitching post is full.");
			return false;
		}
		s_pendingHorseTether.horseRefID = horse->refID;
		s_pendingHorseTether.postRefID = post->refID;
		s_pendingHorseTether.savedLifeState = Actor::kLifeState_Alive;
		Log("tether: queued horse %08X at post %08X", horse->refID, post->refID);
		Hints::Used("horse.tether");
		return true;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (ser->OpenRecord('DRVQ', kHorseTetherRecordVersion)) {
			ser->WriteRecord32((UInt32)s_tetheredHorses.size());
			for (auto& row : s_tetheredHorses) {
				ser->WriteRecord32(row.first);
				ser->WriteRecord32(row.second.postRefID);
				ser->WriteRecord8(row.second.savedLifeState);
			}
		}
	}

	void LoadRecord(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version != kHorseTetherRecordVersion || length < sizeof(UInt32)) {
			Log("tether: ignored state record version %u length %u", version, length);
			return;
		}
		UInt32 count = ser->ReadRecord32();
		if (count > 4096 || length != sizeof(UInt32)
			+ count * kHorseTetherRecordEntrySize) {
			Log("tether: rejected malformed state record count %u length %u",
				count, length);
			return;
		}
		UInt32 loaded = 0;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 horseRefID = ser->ReadRecord32();
			UInt32 postRefID = ser->ReadRecord32();
			UInt8 savedState = ser->ReadRecord8();
			UInt32 horseResolved = 0, postResolved = 0;
			if (!ser->ResolveRefID(horseRefID, &horseResolved)) continue;
			TetheredHorse row;
			row.postRefID = ser->ResolveRefID(postRefID, &postResolved)
				? postResolved : 0;
			row.savedLifeState = ValidHorseTetherLifeState(savedState)
				? savedState : Actor::kLifeState_Alive;
			s_tetheredHorses[horseResolved] = row;
			loaded++;
		}
		Log("tether: loaded %u/%u horses", loaded, count);
	}

	void ClearPersistent(bool loadingSave)
	{
		s_pendingHorseTether = PendingHorseTether();
		if (loadingSave) {
			if (!s_tetherLoadAttempt) {
				s_tetherLoadSnapshot = s_tetheredHorses;
				ResetTetherSnapshotPresentation();
				s_tetherLoadAttempt = true;
				ReleaseAllHorseTethers();
			}
			else s_tetheredHorses.clear();
		}
		else {
			ReleaseAllHorseTethers();
			s_tetherLoadSnapshot.clear();
			s_tetherLoadAttempt = false;
		}
	}

	void OnPostLoad(bool succeeded)
	{
		if (s_tetherLoadAttempt) {
			if (succeeded)
				s_tetherLoadSnapshot.clear();
			else {
				s_tetheredHorses.clear();
				s_tetheredHorses.swap(s_tetherLoadSnapshot);
			}
			s_tetherLoadAttempt = false;
		}
	}

	void PrepareLoad()
	{
		s_tetheredHorses.clear();
		s_pendingHorseTether = PendingHorseTether();
	}

	void Update(float dt, const SceneQueries::Context& context)
	{
		UpdateTetheredHorsePresentations(dt, context);
		s_tetherReconcileTimer += dt;
		if (s_tetherReconcileTimer >= 1.0f) {
			s_tetherReconcileTimer = 0;
			Reconcile();
		}
	}

	bool HasPending() { return s_pendingHorseTether.horseRefID != 0; }
	UInt32 PendingPost() { return s_pendingHorseTether.postRefID; }
	void CancelPending(UInt32 horseRefID)
	{
		if (s_pendingHorseTether.horseRefID == horseRefID)
			s_pendingHorseTether = PendingHorseTether();
	}
}
