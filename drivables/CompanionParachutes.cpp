#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSound.h"
#include "ParachuteRuntime.h"
#include "ParachuteAccess.h"
#include "ParachutePresentation.h"
#include "ParachutePolicy.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "HavokBodyApi.h"
#include "ActorAnimationApi.h"
#include "ActorVelocity.h"
#include "LivingMount.h"
#include "Log.h"
#include "CompanionParachutes.h"
#include "CompanionParachutePolicy.h"
#include "SeatOccupancy.h"
#include "HorseWhistle.h"
#include "HorseCareAccess.h"
#include <cmath>
#include <algorithm>

namespace Drivables
{
namespace CompanionParachutes
{
	using namespace CompanionParachutePolicy;
	constexpr UInt32 kHumanoidActorType = 1;

	struct State
	{
		UInt32 refID = 0;
		UInt32 anim = kChuteAnimNone;
		UInt32 landVariant = 0;
		UInt32 settled = 0;
		NiAVObject* canopy = nullptr;
		float waiting = 0;
		float traceTime = 0;
		float linger = 0;
		bool airborne = false;
		bool deployed = false;
		bool lifeOwned = false;
		bool landOwned = false;
		bool canopyAttempted = false;
		bool cleanupPending = false;
		bool resumeAfterCleanup = false;
	};
	static State states[kCapacity];
	static float scanTime = 0;

	static Actor* Resolve(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		return form && form->IsActor() ? (Actor*)form : nullptr;
	}

	static void Animation(State& state, Actor* actor, UInt32 set)
	{
		if (state.anim == set || !actor) return;
		if (actor && GetChuteAnimOverride()) {
			const char* const* files; UInt32 count;
			ChuteAnimFiles(state.anim, &files, &count);
			for (UInt32 i = 0; i < count; ++i)
				GetChuteAnimOverride()(actor, files[i], false, false, nullptr, false);
			ChuteAnimFiles(set, &files, &count);
			for (UInt32 i = 0; i < count; ++i)
				GetChuteAnimOverride()(actor, files[i], false, true, nullptr, false);
		}
		state.anim = set;
	}

	static void Landing(State& state, Actor* actor, bool enable)
	{
		if (enable == state.landOwned || !actor) return;
		if (actor && GetChuteAnimOverride())
			for (UInt32 i = 0; i < 5; ++i)
				GetChuteAnimOverride()(actor, ChuteLandFiles(state.landVariant)[i],
					false, enable, nullptr, false);
		state.landOwned = enable && actor && GetChuteAnimOverride();
	}

	static void Release(State& state, bool landed)
	{
		Actor* actor = Resolve(state.refID);
		bool hadAnimation = state.anim != kChuteAnimNone;
		Animation(state, actor, kChuteAnimNone);
		if (!landed) Landing(state, actor, false);
		if (state.canopy) {
			NiAVObject* canopy = state.canopy;
			state.canopy = nullptr;
			if (canopy->m_parent) canopy->m_parent->RemoveObject(canopy);
			NiReleaseObject(canopy);
		}
		if (actor && !actor->IsDeleted()) {
			AnimData* anim = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
			if (hadAnimation && state.lifeOwned && anim && IsChuteLoopGroup(
				anim->animGroupIDs[AnimData::kSequence_Movement] & 0xFF)
				&& actor->baseProcess->GetCurrentAction() == kAnimAction_Force_Script_Anim)
				QueueAnimAction(actor, kAnimAction_None, nullptr);
			if (state.lifeOwned && actor->GetRestrained())
				ThisCall<void>(kAddr_SetLifeState, actor, Actor::kLifeState_Alive);
			if (state.lifeOwned && !actor->GetDead()) ResetFallTime(actor);
		}
		state.lifeOwned = false;
		state.canopyAttempted = false;
	}

	static void Finish(State& state, const char* reason)
	{
		if (!state.refID) return;
		if (state.cleanupPending && !Resolve(state.refID)) return;
		Log("chute mate: %08X released (%s)", state.refID, reason);
		Release(state, false);
		//knvse needs a live form for removal. retain only identity/paths until it resolves again
		if (state.anim != kChuteAnimNone || state.landOwned) {
			state.cleanupPending = true;
			return;
		}
		state = State();
	}

	void Reset()
	{
		for (auto& state : states) {
			state.resumeAfterCleanup = false;
			Finish(state, "reset");
		}
		scanTime = 0;
	}

	static State* Add(UInt32 id)
	{
		if (!id || !ChuteSaveReady()) return nullptr;
		State* free = nullptr;
		for (auto& state : states) {
			if (state.refID == id) return nullptr;
			if (!state.refID && !free) free = &state;
		}
		if (!free) return nullptr;
		Actor* actor = Resolve(id);
		if (!actor || actor == PlayerCharacter::GetSingleton() || actor->IsDeleted()
			|| !actor->isTeammate || actor->lifeState != Actor::kLifeState_Alive
			|| SeatOccupancy::IsSeatedOccupant(id) || ChuteAiDriver(id)
			|| IsRegisteredVehicleActor(actor)) return nullptr;
		free->refID = id;
		free->landVariant = id % 3;
		Log("chute mate: %08X armed", id);
		return free;
	}

	void Start(const UInt32* refs, UInt32 count)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !refs) return;
		hkVector4 velocity = ChuteVelocity((bhkCharacterController*)GetCharCtrl(player));
		if (!std::isfinite(player->position.x) || !std::isfinite(player->position.y)
			|| !std::isfinite(player->position.z) || !std::isfinite(player->rotation.z)
			|| !std::isfinite(velocity.x) || !std::isfinite(velocity.y)
			|| !std::isfinite(velocity.z)) return;
		for (UInt32 i = 0; i < count && i < kCapacity; ++i) {
			State* state = Add(refs[i]);
			if (!state) continue;
			Offset offset = Formation((unsigned)(state - states), player->rotation.z);
			Actor* actor = Resolve(state->refID);
			//the ride has already restored life state, collision and gravity
			MoveToRef(actor, player, offset.x, offset.y, 20.0f);
			actor = Resolve(state->refID);
			if (!actor || actor->IsDeleted()) continue;
			SetWalkerVelocity(actor, velocity.x, velocity.y, velocity.z);
			ResetFallTime(actor);
		}
	}

	static void Attach(State& state, Actor* actor, bool& acquired)
	{
		NiNode* root = actor->GetRefNiNode();
		if (!root) return;
		if (!state.canopy && !state.canopyAttempted) {
			if (acquired) return;
			acquired = true;
			state.canopyAttempted = true;
			const char* modelPath = ChuteModelPath();
			void* loader = *(void**)0x11C3B3C;
			NiAVObject* source = loader ? ThisCall<NiAVObject*>(0x447080, loader,
				modelPath, 0, 1, 0, 0, 0) : nullptr;
			if (source) {
				//native NiObject::Clone owns the cloning process and fixes controller targets
				state.canopy = ThisCall<NiAVObject*>(0xA5D680, source);
				if (state.canopy) InterlockedIncrement((LONG*)&state.canopy->m_uiRefCount);
				ThisCall<void>(0x445300, loader, modelPath, (UInt8)1, 1);
			}
			if (!state.canopy) {
				Log("chute mate: %08X canopy unavailable", state.refID);
				return;
			}
			state.canopy->SetHidden(false);
			ThisCall<void>(kAddr_MakeZRotation, &state.canopy->m_transformLocal.rotate, 0.0f);
			state.canopy->m_transformLocal.translate = { 0, 0, 130.0f };
			state.canopy->m_transformLocal.scale = 1.0f;
			Log("chute mate: %08X canopy cloned", state.refID);
		}
		if (state.canopy && state.canopy->m_parent != root) {
			if (state.canopy->m_parent) state.canopy->m_parent->RemoveObject(state.canopy);
			root->AddObject(state.canopy, true);
			UpdateSceneObject((UInt8*)root);
		}
	}

	static void Scan(PlayerCharacter* player)
	{
		UInt32 refs[kCapacity], count = 0, visited = 0;
		for (auto it = player->teammates.Begin(); it && visited < 128; ++it, ++visited) {
			TESObjectREFR* ref = it.Get();
			if (ref && ref != player && count < kCapacity) refs[count++] = ref->refID;
		}
		for (UInt32 i = 0; i < count; ++i) {
			Actor* actor = Resolve(refs[i]);
			if (!actor || actor->IsDeleted() || actor->GetDead()) continue;
			if (!HorseWhistleSameSpace(actor, player)) continue;
			NiVector3 delta = { actor->position.x - player->position.x,
				actor->position.y - player->position.y, actor->position.z - player->position.z };
			if (delta.x * delta.x + delta.y * delta.y + delta.z * delta.z > 2100.0f * 2100.0f) continue;
			bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(actor);
			//on-foot followers must actually jump; never pull a grounded teammate off a cliff
			if (cc && cc->surfaceInfo.supportedState == 0 && cc->fallTimeElapsed > 0.4f
				&& !ActorInWater(actor)) Add(actor->refID);
		}
	}

	void Update(float dt)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || player->GetDead() || !ChuteSaveReady()) { Reset(); return; }
		if (ChuteCanopyOpen() && !ChutePlayerDriving()) {
			scanTime -= dt;
			if (scanTime <= 0) { scanTime = 0.5f; Scan(player); }
		} else scanTime = 0;
		hkVector4 playerVelocity = ChuteVelocity((bhkCharacterController*)GetCharCtrl(player));
		bool acquired = false;
		for (unsigned i = 0; i < kCapacity; ++i) {
			State& state = states[i];
			if (!state.refID) continue;
			Actor* actor = Resolve(state.refID);
			if (state.cleanupPending) {
				if (actor) {
					UInt32 resumeID = state.resumeAfterCleanup ? state.refID : 0;
					bool deployed = state.deployed;
					Finish(state, "deferred override cleanup");
					if (resumeID && !state.refID) {
						state.refID = resumeID;
						state.landVariant = resumeID % 3;
						state.deployed = deployed;
					}
				}
				continue;
			}
			if (!actor || actor->IsDeleted() || actor->GetDead() || !actor->isTeammate
				|| SeatOccupancy::IsSeatedOccupant(state.refID) || ChuteAiDriver(state.refID)) {
				Finish(state, "unavailable"); continue;
			}
			if (state.linger > 0) {
				state.linger -= dt;
				if (state.linger <= 0) Finish(state, "land complete");
				continue;
			}
			if (!HorseWhistleSameSpace(actor, player)) {
				Finish(state, "world changed"); continue;
			}
			bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(actor);
			if (!cc || !actor->GetRefNiNode()) {
				if (state.lifeOwned || state.canopy) Release(state, false);
				state.waiting += dt;
				if (state.waiting >= 5.0f) Finish(state, "3d unavailable");
				continue;
			}
			if (ActorInWater(actor)) { Finish(state, "water"); continue; }
			if (cc->surfaceInfo.supportedState != 0) {
				if (state.airborne && ++state.settled >= 2) {
					if (!state.deployed) { Finish(state, "landed without deployment"); continue; }
					Release(state, true);
					state.linger = 2.0f;
					Log("chute mate: %08X landed", state.refID);
				} else if (!state.airborne) {
					state.waiting += dt;
					if (state.waiting >= ParachutePolicy::kExitGrace) Finish(state, "no airborne handoff");
				}
				continue;
			}
			state.airborne = true;
			state.settled = 0;
			state.waiting = 0;
			if (!FlightAllowed(state.deployed, ChuteCanopyOpen(), ChuteCutAway())) {
				if (state.deployed) {
					state.deployed = false;
					Release(state, false);
					Log("chute mate: %08X cut away with player", state.refID);
				}
				continue;
			}
			state.deployed = true;
			if (!state.lifeOwned && actor->lifeState == Actor::kLifeState_Alive) {
				state.lifeOwned = true;
				ThisCall<void>(kAddr_SetLifeState, actor, Actor::kLifeState_Restrained);
			}
			if (!state.lifeOwned || !actor->GetRestrained()) { Finish(state, "external life state"); continue; }
			hkVector4 velocity = ChuteVelocity(cc);
			if (!std::isfinite(velocity.x) || !std::isfinite(velocity.y) || !std::isfinite(velocity.z)
				|| !std::isfinite(playerVelocity.x) || !std::isfinite(playerVelocity.y)
				|| !std::isfinite(playerVelocity.z) || !std::isfinite(actor->position.x)
				|| !std::isfinite(actor->position.y) || !std::isfinite(actor->position.z)
				|| !std::isfinite(player->position.x) || !std::isfinite(player->position.y)
				|| !std::isfinite(player->position.z) || !std::isfinite(player->rotation.z)) {
				Finish(state, "invalid flight sample"); continue;
			}
			state.traceTime += dt;
			if (state.traceTime >= 2.0f) {
				state.traceTime = 0;
				AnimData* anim = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
				Log("chute mate: %08X flight anim %u v %.1f/%.1f/%.1f dz %.1f",
					state.refID, anim ? anim->animGroupIDs[AnimData::kSequence_Movement] & 0xFF : 0xFF,
					velocity.x, velocity.y, velocity.z, (actor->position.z - player->position.z) / kUnitsPerMetre);
			}
			Offset offset = Formation(i, player->rotation.z);
			float dx = (player->position.x + offset.x - actor->position.x) / kUnitsPerMetre;
			float dy = (player->position.y + offset.y - actor->position.y) / kUnitsPerMetre;
			float sink = Sink((actor->position.z - player->position.z) / kUnitsPerMetre,
				-playerVelocity.z / kHavokPerMetre);
			auto horizontal = Follow({ velocity.x / kHavokPerMetre, velocity.y / kHavokPerMetre },
				dx, dy, playerVelocity.x / kHavokPerMetre, playerVelocity.y / kHavokPerMetre, dt);
			if (!std::isfinite(horizontal.x) || !std::isfinite(horizontal.y) || !std::isfinite(sink)) {
				Finish(state, "invalid velocity"); continue;
			}
			SetWalkerVelocity(actor, horizontal.x * kHavokPerMetre,
				horizontal.y * kHavokPerMetre, -sink * kHavokPerMetre);
			ResetFallTime(actor, (UInt8*)cc);
			Attach(state, actor, acquired);
			if (actor->GetActorType() != kHumanoidActorType) continue;
			BindChuteAnimations();
			if (!GetChuteAnimOverride()) continue;
			//hysteresis avoids alternating hang/tuck when matching a nearly constant descent
			UInt32 set = state.anim == kChuteAnimCrouch
				? (sink < 5.0f ? kChuteAnimHang : kChuteAnimCrouch)
				: (sink > 6.0f ? kChuteAnimCrouch : kChuteAnimHang);
			bool changed = state.anim != set;
			Animation(state, actor, set);
			Landing(state, actor, true);
			AnimData* anim = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
			if (anim && (changed || !IsChuteLoopGroup(
				anim->animGroupIDs[AnimData::kSequence_Movement] & 0xFF)))
				actor->PlayAnimGroup(LivingMount::kJumpLoopGroup);
		}
	}

	void Suspend()
	{
		for (auto& state : states) {
			if (!state.refID || state.cleanupPending) continue;
			if (state.linger > 0) Finish(state, "save after landing");
			else Release(state, false);
		}
	}

	void Save(NVSESerializationInterface* ser)
	{
		UInt32 count = 0;
		for (const auto& state : states)
			if (state.refID && !state.cleanupPending && state.linger <= 0) ++count;
		if (!count || !ser->OpenRecord('DCPF', 2)) return;
		ser->WriteRecord32(count);
		for (const auto& state : states)
			if (state.refID && !state.cleanupPending && state.linger <= 0) {
				ser->WriteRecord32(state.refID);
				ser->WriteRecord32(state.deployed ? 1u : 0u);
			}
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if ((version != 1 && version != 2) || length < sizeof(UInt32)) return;
		UInt32 count = 0;
		UInt32 stride = version == 2 ? 2 : 1;
		if (ser->ReadRecordData(&count, sizeof(count)) != sizeof(count)
			|| count > kCapacity || length != sizeof(UInt32) * (count * stride + 1)) return;
		for (UInt32 i = 0; i < count; ++i) {
			UInt32 saved = 0, id = 0;
			if (ser->ReadRecordData(&saved, sizeof(saved)) != sizeof(saved)) return;
			//legacy flights had no deployment flag; wait for the player's canopy
			UInt32 deployed = 0;
			if (version == 2 && (ser->ReadRecordData(&deployed, sizeof(deployed)) != sizeof(deployed)
				|| deployed > 1)) return;
			if (!ser->ResolveRefID(saved, &id) || !id) continue;
			bool duplicate = false;
			for (auto& state : states) if (state.refID == id) {
				duplicate = true;
				if (state.cleanupPending) {
					state.resumeAfterCleanup = true;
					state.deployed = deployed != 0;
				}
			}
			if (duplicate) continue;
			for (auto& state : states) if (!state.refID) {
				state.refID = id;
				state.landVariant = id % 3;
				state.deployed = deployed != 0;
				break;
			}
		}
	}
}
}
