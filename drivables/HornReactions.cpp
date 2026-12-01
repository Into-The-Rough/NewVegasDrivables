#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameForms.h"
#include "HornReactions.h"
#include "Config.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>
#include <cstring>

namespace Drivables::HornReactions
{
	constexpr UInt32 kTopic_PlayerFireWeapon = 0xCB;
	constexpr UInt32 kTopic_Hello = 0xD2;
	constexpr UInt32 kTopic_Hit = 0xDD;
	constexpr UInt32 kTopic_AvoidThreat = 0xED;
	constexpr UInt32 kTopic_NormalToAlert = 0xF4;
	constexpr UInt32 kTopic_AlertIdle = 0x104;
	constexpr UInt32 kMaxCandidates = 16;
	constexpr UInt32 kMaxCooldowns = 64;
	constexpr UInt32 kMaxVoices = 2;
	constexpr DWORD kHornScanCooldownMs = 750;

	enum Reaction
	{
		kReaction_Ignore,
		kReaction_Notice,
		kReaction_Annoyed,
		kReaction_Alarmed,
		kReaction_Hit,
		kReaction_Hello,
		kReaction_Count
	};

	struct Candidate
	{
		UInt32 refID;
		float distanceSq;
	};

	struct Cooldown
	{
		UInt32 refID;
		DWORD tick;
	};

	static TESTopic* s_playerFireWeapon = nullptr;
	static TESTopic* s_hello = nullptr;
	static TESTopic* s_hit = nullptr;
	static TESTopic* s_avoidThreat = nullptr;
	static TESTopic* s_normalToAlert = nullptr;
	static TESTopic* s_alertIdle = nullptr;
	static Cooldown s_cooldowns[kMaxCooldowns] = {};
	static DWORD s_lastHornTick = 0;
	static UInt32 s_rng = 0x9E3779B9;

	static TESTopic* ResolveTopic(UInt32 refID)
	{
		TESForm* form = LookupForm(refID);
		return form && form->typeID == kFormType_TESTopic ? (TESTopic*)form : nullptr;
	}

	void Init()
	{
		s_playerFireWeapon = ResolveTopic(kTopic_PlayerFireWeapon);
		s_hello = ResolveTopic(kTopic_Hello);
		s_hit = ResolveTopic(kTopic_Hit);
		s_avoidThreat = ResolveTopic(kTopic_AvoidThreat);
		s_normalToAlert = ResolveTopic(kTopic_NormalToAlert);
		s_alertIdle = ResolveTopic(kTopic_AlertIdle);
		s_rng ^= GetTickCount();
		UInt32 available = (s_playerFireWeapon ? 1u : 0u) | (s_hello ? 2u : 0u)
			| (s_hit ? 4u : 0u) | (s_avoidThreat ? 8u : 0u)
			| (s_normalToAlert ? 16u : 0u) | (s_alertIdle ? 32u : 0u);
		Log("horn: cosmetic npc reactions installed, topics %02X/3F", available);
	}

	void Reset()
	{
		memset(s_cooldowns, 0, sizeof s_cooldowns);
		s_lastHornTick = 0;
	}

	static UInt32 Random(UInt32 upper)
	{
		s_rng = s_rng * 1664525u + 1013904223u;
		return upper ? (s_rng >> 8) % upper : 0;
	}

	static bool SameSpace(TESObjectREFR* origin, TESObjectREFR* actor)
	{
		if (!origin || !actor || !origin->parentCell || !actor->parentCell) return false;
		if (origin->parentCell->IsInterior()) return origin->parentCell == actor->parentCell;
		return !actor->parentCell->IsInterior() && origin->parentCell->worldSpace
			&& origin->parentCell->worldSpace == actor->parentCell->worldSpace;
	}

	static void AddCandidate(Candidate* candidates, UInt32& count,
		UInt32 refID, float distanceSq)
	{
		if (count < kMaxCandidates) {
			candidates[count].refID = refID;
			candidates[count].distanceSq = distanceSq;
			count++;
		}
		else {
			if (distanceSq >= candidates[count - 1].distanceSq) return;
			candidates[count - 1].refID = refID;
			candidates[count - 1].distanceSq = distanceSq;
		}
		for (UInt32 i = count - 1; i && candidates[i].distanceSq < candidates[i - 1].distanceSq; i--) {
			Candidate swap = candidates[i - 1];
			candidates[i - 1] = candidates[i];
			candidates[i] = swap;
		}
	}

	static bool CoolingDown(UInt32 refID, DWORD now, DWORD cooldownMs)
	{
		if (!cooldownMs) return false;
		for (UInt32 i = 0; i < kMaxCooldowns; i++)
			if (s_cooldowns[i].refID == refID)
				return now - s_cooldowns[i].tick < cooldownMs;
		return false;
	}

	static void StartCooldown(UInt32 refID, DWORD now)
	{
		UInt32 slot = 0;
		DWORD oldestAge = 0;
		for (UInt32 i = 0; i < kMaxCooldowns; i++) {
			if (s_cooldowns[i].refID == refID || !s_cooldowns[i].refID) {
				slot = i;
				break;
			}
			DWORD age = now - s_cooldowns[i].tick;
			if (age > oldestAge) {
				oldestAge = age;
				slot = i;
			}
		}
		s_cooldowns[slot].refID = refID;
		s_cooldowns[slot].tick = now;
	}

	static Actor* ResolveEligible(const Candidate& candidate, TESObjectREFR* origin,
		PlayerCharacter* player, float radiusSq, float& distanceSq)
	{
		TESForm* form = LookupForm(candidate.refID);
		if (!form || form->typeID != kFormType_Character) return nullptr;
		Actor* actor = (Actor*)form;
		if (actor == player || actor == origin || !actor->refID || !SameSpace(origin, actor)
			|| actor->lifeState != Actor::kLifeState_Alive || actor->isTeammate
			|| actor->isInCombat || actor->combatTarget || !actor->baseProcess
			|| actor->baseProcess->processLevel != 0 || !actor->GetRefNiNode())
			return nullptr;
		float dx = actor->position.x - origin->position.x;
		float dy = actor->position.y - origin->position.y;
		float dz = actor->position.z - origin->position.z;
		distanceSq = dx * dx + dy * dy + dz * dz;
		if (!std::isfinite(distanceSq) || distanceSq > radiusSq || actor->GetDisabled()
			|| actor->GetIsGhost() || actor->GetHasKnockedState()
			|| actor->GetSitSleepState() >= 6 || actor->GetCombatController())
			return nullptr;
		HighProcess* process = (HighProcess*)actor->baseProcess;
		if (actor->isTalking || actor->talkedToActor || actor->voiceTimer > 0
			|| process->greetingFlag || process->isDoingSayTo || process->dialogHeadTrack
			|| process->GetSubtitleItem()
			|| process->playedSounds[0].soundKey != 0xFFFFFFFF
			|| process->playedSounds[1].soundKey != 0xFFFFFFFF)
			return nullptr;
		return actor;
	}

	static Reaction ChooseReaction(Actor* actor, float edge)
	{
		int weights[kReaction_Count] = { 35, 25, 18, 10, 5, 7 };
		if (edge > 1.0f) edge = 1.0f;
		if (edge > 0) weights[kReaction_Ignore] += (int)(edge * 20.0f);
		float confidenceValue = actor->avOwner.GetActorValue(kAVCode_Confidence);
		float aggressionValue = actor->avOwner.GetActorValue(kAVCode_Aggression);
		int confidence = std::isfinite(confidenceValue) ? (int)(confidenceValue + 0.5f) : 2;
		int aggression = std::isfinite(aggressionValue) ? (int)(aggressionValue + 0.5f) : 1;
		if (confidence < 0) confidence = 0;
		if (confidence > 4) confidence = 4;
		if (aggression < 0) aggression = 0;
		if (aggression > 3) aggression = 3;
		if (confidence == 0) {
			weights[kReaction_Alarmed] += 18;
			weights[kReaction_Annoyed] -= 7;
			weights[kReaction_Ignore] -= 3;
		}
		else if (confidence == 1) {
			weights[kReaction_Alarmed] += 10;
			weights[kReaction_Annoyed] -= 4;
		}
		else if (confidence >= 3) {
			weights[kReaction_Alarmed] -= confidence == 4 ? 8 : 6;
			weights[kReaction_Annoyed] += confidence == 4 ? 7 : 5;
			weights[kReaction_Hit] += confidence == 4 ? 4 : 2;
		}
		if (aggression == 0) {
			weights[kReaction_Alarmed] += 6;
			weights[kReaction_Annoyed] -= 5;
			weights[kReaction_Hit] -= 2;
		}
		else if (aggression >= 2) {
			weights[kReaction_Annoyed] += 5;
			weights[kReaction_Hit] += 3;
			weights[kReaction_Ignore] -= 3;
		}
		UInt32 total = 0;
		for (UInt32 i = 0; i < kReaction_Count; i++) {
			if (weights[i] < 0) weights[i] = 0;
			total += weights[i];
		}
		UInt32 roll = Random(total);
		for (UInt32 i = 0; i < kReaction_Count; i++) {
			if (roll < (UInt32)weights[i]) return (Reaction)i;
			roll -= weights[i];
		}
		return kReaction_Ignore;
	}

	static TESTopic* TopicForReaction(Reaction reaction, const char*& name)
	{
		switch (reaction) {
		case kReaction_Notice:
			name = "notice";
			return Random(2) ? s_normalToAlert : s_alertIdle;
		case kReaction_Annoyed:
			name = "annoyed";
			return s_playerFireWeapon;
		case kReaction_Alarmed:
			name = "alarmed";
			return s_avoidThreat;
		case kReaction_Hit:
			name = "hit";
			return s_hit;
		case kReaction_Hello:
			name = "hello";
			return s_hello;
		default:
			name = "ignore";
			return nullptr;
		}
	}

	static bool Speak(Actor* actor, PlayerCharacter* player, TESTopic* topic)
	{
		if (!actor || !player || !topic) return false;
		//the high-level voice primitive runs topic result scripts; direct selection keeps this cosmetic
		DialogueItem* item = topic->CreateDialogueItem(actor, player, nullptr, nullptr, false);
		if (!item) return false;
		DialogueResponse* response = item->FirstResponse() ? item->GetCurrentResponse() : nullptr;
		bool spoke = false;
		if (response && response->voiceFileName.m_data && *response->voiceFileName.m_data) {
			Sound sound;
			actor->SpeakSoundFunction(response->voiceFileName.m_data, sound,
				response->emotionType, (UInt32)response->emotionValue,
				response->responseText.m_dataLen, nullptr, nullptr, nullptr,
				true, false, false, true, true);
			spoke = sound.soundKey != 0xFFFFFFFF;
		}
		item->Destroy();
		return spoke;
	}

	void OnHorn(TESObjectREFR* origin, PlayerCharacter* player, const Config& config)
	{
		if (!config.hornNpcReactions || !origin || !player) return;
		float radius = config.hornNpcReactionRadius;
		if (!std::isfinite(radius) || radius <= 0) return;
		if (radius > 10000.0f) radius = 10000.0f;
		DWORD now = GetTickCount();
		if (s_lastHornTick && now - s_lastHornTick < kHornScanCooldownMs) return;
		s_lastHornTick = now;
		float cooldown = config.hornNpcReactionCooldown;
		if (!std::isfinite(cooldown) || cooldown < 0) cooldown = 0;
		if (cooldown > 120.0f) cooldown = 120.0f;
		DWORD cooldownMs = (DWORD)(cooldown * 1000.0f);
		float radiusSq = radius * radius;
		ProcessManager* manager = ProcessManager::Get();
		if (!manager || !manager->objects.data) return;
		UInt32 upper = manager->objects.firstFreeEntry;
		if (upper > manager->objects.capacity) upper = manager->objects.capacity;
		UInt32 begin = manager->beginOffsets[0];
		UInt32 end = manager->endOffsets[0];
		if (begin > upper) begin = upper;
		if (end > upper) end = upper;
		if (end < begin) end = begin;
		Candidate candidates[kMaxCandidates] = {};
		UInt32 candidateCount = 0;
		UInt32 nearby = 0;
		for (UInt32 i = begin; i < end; i++) {
			MobileObject* object = manager->objects.data[i];
			if (!object || object->typeID != kFormType_Character) continue;
			Actor* actor = (Actor*)object;
			if (actor == player || actor == origin || !actor->refID || !actor->parentCell
				|| !actor->renderState || !actor->renderState->rootNode
				|| !actor->baseProcess || actor->baseProcess->processLevel != 0
				|| actor->lifeState != Actor::kLifeState_Alive || actor->isTeammate
				|| actor->isInCombat || actor->combatTarget || !SameSpace(origin, actor))
				continue;
			float dx = actor->position.x - origin->position.x;
			float dy = actor->position.y - origin->position.y;
			float dz = actor->position.z - origin->position.z;
			float distanceSq = dx * dx + dy * dy + dz * dz;
			if (!std::isfinite(distanceSq) || distanceSq > radiusSq) continue;
			nearby++;
			AddCandidate(candidates, candidateCount, actor->refID, distanceSq);
		}

		UInt32 eligible = 0;
		UInt32 ignored = 0;
		UInt32 cooling = 0;
		UInt32 voiced = 0;
		for (UInt32 i = 0; i < candidateCount && voiced < kMaxVoices; i++) {
			float distanceSq = 0;
			Actor* actor = ResolveEligible(candidates[i], origin, player, radiusSq, distanceSq);
			if (!actor) continue;
			eligible++;
			if (CoolingDown(actor->refID, now, cooldownMs)) {
				cooling++;
				continue;
			}
			UInt32 actorID = actor->refID;
			StartCooldown(actorID, now);
			s_rng ^= actorID;
			Reaction reaction = ChooseReaction(actor, distanceSq / radiusSq);
			if (reaction == kReaction_Ignore) {
				ignored++;
				continue;
			}
			const char* name = nullptr;
			TESTopic* topic = TopicForReaction(reaction, name);
			if (Speak(actor, player, topic)) {
				voiced++;
				Log("horn: npc %08X voiced %s", actorID, name);
			}
		}
		Log("horn: high %u nearby %u eligible %u cooling %u ignored %u voiced %u",
			end - begin, nearby, eligible, cooling, ignored, voiced);
	}
}
