#ifndef PEDESTRIAN_AVOIDANCE_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameData.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/FlightQuery.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/VehicleCombat.h"
#include "drivables/RideApi.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/Log.h"
#include "internal/RagdollSpring.h"
#endif
#include "drivables/PedestrianAvoidance.h"
#include "dynamics/PedestrianAvoidance.h"
#include <cstdint>
#include <cstring>

namespace Drivables::PedestrianAvoidance
{
	using namespace PedestrianAvoidancePolicy;
	constexpr unsigned kCharacterActorType = 1;
	constexpr unsigned kDodgeForwardGroup = 11, kDodgeBackGroup = 12, kDodgeLeftGroup = 13, kDodgeRightGroup = 14;
	constexpr unsigned kFastForwardGroup = 7, kFastBackGroup = 8, kFastLeftGroup = 9, kFastRightGroup = 10;
	constexpr unsigned kFastToWalkGroup = 4;
	constexpr unsigned kMaxReports = 300;
	constexpr unsigned kActorSnapshotCapacity = 512;
	constexpr unsigned kCandidatesPerScan = 128;
	constexpr unsigned kAvoidThreatTopic = 0xED;
	constexpr unsigned kInvalidSound = 0xFFFFFFFF;
	constexpr float kSpeechCooldown = 10;
	constexpr float kSpeechGap = 1.25f;
	constexpr unsigned kMoving = ActorMover::kMoveFlag_Forward | ActorMover::kMoveFlag_Backward
		| ActorMover::kMoveFlag_Left | ActorMover::kMoveFlag_Right;
	constexpr unsigned kOffGround = ActorMover::kMoveFlag_Swimming | ActorMover::kMoveFlag_Jump
		| ActorMover::kMoveFlag_Flying | ActorMover::kMoveFlag_Fall;
	struct Entry
	{
		unsigned actorID = 0, baseID = 0, vehicleID = 0, group = 0, flags = 0;
		std::uintptr_t root = 0, sequence = 0, mover = 0;
		uint64_t yield = 0;
		Vec start, destination;
		int action = kAnimAction_Dodge;
		float age = 0, duration = 0.6f;
	};
	struct Cooldown { unsigned id = 0; float remaining = 0; };
	static Entry s_entries[kCapacity];
	struct YieldOwner {
		YieldTicket ticket;
		Entry identity;
		uintptr_t vehicleRoot = 0, process = 0, controller = 0, mover = 0;
		YieldResult result = YieldResult::Unavailable;
		float idle = 0, side = 0;
	};
	static YieldOwner s_yields[16];
	static uint64_t s_yieldSerial = 0;
	static Cooldown s_cooldowns[kActorSnapshotCapacity];
	static Cooldown s_speechCooldowns[64];
	struct VoiceProbe { unsigned actorID = 0; Sound sound; float age = 0; bool observed = false; };
	static VoiceProbe s_voiceProbe;
	static float s_speechGap = 0;
	static float s_timer = 0;
	static unsigned s_generation = 0, s_reports = 0, s_scanOffset = 0;
	static bool s_updating = false;

	static Vec Position(Actor* actor) { return { actor->position.x, actor->position.y, actor->position.z }; }

	static Actor* Resolve(unsigned id)
	{
		auto form = LookupForm(id);
		if (!form || !form->IsActor()) return nullptr;
		auto actor = (Actor*)form;
		return !actor->IsDeleted() && !actor->GetDisabled() && actor->baseForm && actor->parentCell
			&& actor->GetRefNiNode() && actor->baseProcess && actor->baseProcess->processLevel == 0 ? actor : nullptr;
	}

	static Actor* Owner(const Entry& e)
	{
		auto actor = Resolve(e.actorID);
		if (!actor || actor->baseForm->refID != e.baseID || (std::uintptr_t)actor->GetRefNiNode() != e.root) return nullptr;
		return actor;
	}

	static bool Forced(Actor* actor, const Entry& e)
	{
		auto mover = actor->actorMover;
		return mover && (std::uintptr_t)mover == e.mover && mover->forcedMoveMode
			&& mover->forcedMovementFlags == e.flags;
	}
	static bool Dodging(Actor* actor, const Entry& e);
	static void Release(const Entry& e)
	{
		auto actor = Owner(e);
		if (actor && Forced(actor, e)) actor->actorMover->ClearForcedMoveMode();
		actor = Owner(e);
		if (actor && Dodging(actor, e)) actor->GetAnimData()->BlendSequence(AnimData::kSequence_Movement);
	}

	static void Finish(unsigned slot, const char* reason, bool interrupted = true)
	{
		Entry e = s_entries[slot];
		s_entries[slot] = {};
		if (!e.actorID) return;
		if (e.yield)
			for (auto& request : s_yields) {
				if (request.ticket.serial == e.yield) request.result = interrupted ? YieldResult::Interrupted : YieldResult::Finished;
			}
		auto actor = Owner(e);
		if (s_reports++ < kMaxReports) Log("pedestrian avoid: end actor %08X group %u %s age %.2f moved %.1f remaining %.1f",
			e.actorID, e.group, reason, e.age, actor ? Distance(Position(actor), e.start) : -1,
			actor ? Distance(Position(actor), e.destination) : -1);
		Release(e);
	}

	void Reset()
	{
		++s_generation;
		s_timer = 0;
		for (auto& c : s_cooldowns) c = {};
		for (auto& c : s_speechCooldowns) c = {};
		s_speechGap = 0;
		s_voiceProbe = {};
		for (unsigned i = 0; i < kCapacity; ++i) Finish(i, "reset");
		for (auto& request : s_yields) request = {};
	}

	static bool Eligible(Actor* actor, bool admission)
	{
		if (actor == PlayerCharacter::GetSingleton() || actor->GetActorType() != kCharacterActorType
			|| actor->lifeState != Actor::kLifeState_Alive || actor->GetHasKnockedState()
			|| actor->GetSitSleepState() || actor->IsInCombat(false) || actor->isTalking
			|| actor->talkedToActor || actor->GetIsGhost() || !actor->actorMover
			|| IsRegisteredVehicleActor(actor) || IsLivingMountActor(actor) || IsCombatSurrogate(actor->refID)
			|| SeatOccupancy::IsSeatedOccupant(actor->refID) || RideVehicleForDriver(actor->refID)) return false;
		unsigned flags = actor->actorMover->GetMovementFlags();
		if (flags & kOffGround) return false;
		if (!admission) return true;
		if ((flags & kMoving) || actor->baseProcess->GetInterruptPackage()
			|| actor->actorMover->forcedMoveMode || actor->baseProcess->GetCurrentAction() != kAnimAction_None) return false;
		auto package = actor->baseProcess->GetCurrentPackage();
		if (!package) return true;
		//only interrupt ordinary activity in this trial; leave scripted and special procedures alone
		switch (package->type) {
		case TESPackage::kPackageType_Explore:
		case TESPackage::kPackageType_Wander:
		case TESPackage::kPackageType_Travel:
		case TESPackage::kPackageType_Sandbox:
		case TESPackage::kPackageType_Patrol:
		case TESPackage::kPackageType_Guard:
		case TESPackage::kPackageType_DoNothing: return true;
		default: return false;
		}
	}

	static bool Cooling(unsigned id)
	{
		for (const auto& c : s_cooldowns) if (c.id == id && c.remaining > 0) return true;
		for (const auto& e : s_entries) if (e.actorID == id) return true;
		return false;
	}

	static void Cool(unsigned id, float duration)
	{
		auto oldest = &s_cooldowns[0];
		for (auto& c : s_cooldowns) {
			if (c.id == id) { oldest = &c; break; }
			if (c.remaining < oldest->remaining) oldest = &c;
		}
		*oldest = {id, duration};
	}

	static bool ReadCorridor(Corridor& out, TESObjectCELL*& cell)
	{
		if (!s_playerSession.driving || !s_playerSession.driveActive || !s_cfg.pedestrianAvoidance
			|| !s_cfg.oneBody || !s_cfg.havokDrive || !s_cfg.nodeWheels || HasExposedRider(s_cfg)
			|| s_cfg.hopper || s_cfg.hoverRigidFlight || !HkActive()
			|| !std::isfinite(s_hkImpScale) || s_hkImpScale <= 0) return false;
		auto form = LookupForm(s_hkProxyID ? s_hkProxyID : s_playerSession.vehRefID);
		if (!form || form->typeID != kFormType_TESObjectREFR) return false;
		auto hull = (TESObjectREFR*)form;
		if (!hull->parentCell || hull->IsDeleted() || hull->GetDisabled()) return false;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(hull, &wrapper, &root);
		if (!body || !body->pWorld) return false;
		float scale = kHavokPerGameVel * s_hkImpScale;
		float vx = body->motion.linVelocity.x / scale, vy = body->motion.linVelocity.y / scale;
		float speed = std::sqrt(vx * vx + vy * vy);
		if (!std::isfinite(speed) || speed < 210 || speed > 4000) return false;
		FlightShell::Vec3 lo, hi;
		if (!FlightQuery::ReadShapeAabb(hull, lo, hi)) return false;
		out.forward = {vx / speed, vy / speed, 0};
		out.side = {-out.forward.y, out.forward.x, 0};
		out.speed = speed;
		constexpr float kUnits = FlightShell::kGameUnitsPerHavokPos;
		hkVector4 center, local((lo.x + hi.x) * 0.5f / kUnits,
			(lo.y + hi.y) * 0.5f / kUnits, (lo.z + hi.z) * 0.5f / kUnits, 0);
		RagdollSpring::ToWorld(center, body, local);
		out.center = {center.x * kUnits, center.y * kUnits, center.z * kUnits};
		const auto& rotation = body->motion.motionState.transform.rotation;
		auto extent = [&](Vec axis) {
			hkVector4 direction(axis.x, axis.y, axis.z, 0), rotated;
			rotated.SetPS(rotation.MultiplyVector(direction.PS()));
			return (std::fabs(rotated.x) * (hi.x - lo.x) + std::fabs(rotated.y) * (hi.y - lo.y)
				+ std::fabs(rotated.z) * (hi.z - lo.z)) * 0.5f;
		};
		out.halfLength = extent(out.forward);
		out.halfWidth = extent(out.side);
		float halfHeight = extent({0, 0, 1});
		out.bottom = out.center.z - halfHeight;
		out.top = out.center.z + halfHeight;
		cell = hull->parentCell;
		return Finite(out.center);
	}

	static const char* RouteRejection(Actor* actor, EscapePlan& escape)
	{
		Entry identity;
		identity.actorID = actor->refID;
		identity.baseID = actor->baseForm->refID;
		identity.root = (uintptr_t)actor->GetRefNiNode();
		uintptr_t process = (uintptr_t)actor->baseProcess, mover = (uintptr_t)actor->actorMover;
		unsigned generation = s_generation;
		auto current = [&]() {
			if (generation != s_generation) return false;
			auto owner = Owner(identity);
			return owner && (uintptr_t)owner->baseProcess == process && (uintptr_t)owner->actorMover == mover;
		};
		Vec from = Position(actor), to = escape.destination;
		unsigned filter = VehicleFilterInfo(actor, LAYER_CAMERAPICK);
		//navmesh can lie below road collision; measure steps on the physical surface
		unsigned steps = (unsigned)std::ceil(escape.distance / 48.0f);
		float previous = from.z;
		float startFloor = from.z;
		for (unsigned i = 0; i <= steps; ++i) {
			float t = (float)i / steps;
			NiVector3 point = {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, previous};
			float fraction = 0;
			bool complete = false;
			NiVector3 normal;
			bool hit = ProbeRay(point.x, point.y, previous + 24, point.x, point.y, previous - 24,
				filter, &fraction, nullptr, nullptr, nullptr, nullptr, &normal, false, &complete);
			if (!current()) return "query-interrupted";
			if (!complete) return "ground-query-incomplete";
			if (!hit) return "no-ground";
			if (!std::isfinite(fraction) || fraction < 0 || fraction > 1) return "ground-height";
			if (!std::isfinite(normal.z) || normal.z < 0.65f) return "ground-slope";
			float floor = previous + 24 - 48 * fraction;
			if (std::fabs(floor - previous) > 20 || std::fabs(floor - from.z) > 32) {
				if (s_reports++ < kMaxReports) Log("pedestrian avoid: floor actor %08X sample %u/%u actorZ %.1f previous %.1f collision %.1f",
					identity.actorID, i, steps, from.z, previous, floor);
				return std::fabs(floor - previous) > 20 ? "floor-step" : "floor-height";
			}
			if (!i) startFloor = floor;
			previous = floor;
		}
		to.z = previous + 2;
		float dx = (to.x - from.x) / escape.distance, dy = (to.y - from.y) / escape.distance;
		for (float offset : {-18.0f, 0.0f, 18.0f}) {
			for (float height : {24.0f, 64.0f}) {
				float fraction = 0;
				bool complete = false;
				bool hit = ProbeRay(from.x - dy * offset, from.y + dx * offset, from.z + height,
					to.x - dy * offset, to.y + dx * offset, to.z + height, filter, &fraction,
					nullptr, nullptr, nullptr, nullptr, nullptr, false, &complete);
				if (!current()) return "query-interrupted";
				if (!complete) return "clearance-query-incomplete";
				if (hit) return "obstacle";
			}
		}
		escape.destination = to;
		if (s_reports++ < kMaxReports) Log("pedestrian avoid: route actor %08X actorZ %.1f ground %.1f destinationZ %.1f",
			identity.actorID, from.z, startFloor, to.z);
		return nullptr;
	}

	static Cooldown* SpeechSlot(unsigned id)
	{
		if (s_speechGap > 0) return nullptr;
		Cooldown* free = nullptr;
		for (auto& c : s_speechCooldowns) {
			if (c.id == id) return c.remaining <= 0 ? &c : nullptr;
			if (c.remaining <= 0 && !free) free = &c;
		}
		return free;
	}

	static Actor* SpeechActor(const Entry& identity)
	{
		if (!s_playerSession.driving || identity.vehicleID != s_playerSession.vehRefID
			|| !s_cfg.pedestrianAvoidance) return nullptr;
		auto actor = Resolve(identity.actorID);
		if (!actor || actor->baseForm->refID != identity.baseID || (std::uintptr_t)actor->GetRefNiNode() != identity.root
			|| !Eligible(actor, false)) return nullptr;
		if (actor->baseProcess->GetInterruptPackage()) return nullptr;
		//the sdk omits actor::istalking; the native query includes process-owned speech
		return ThisCall<bool>(0x8A67F0, actor) ? nullptr : actor;
	}

	static void Speak(const Entry& identity, const Threat& threat, const char* route)
	{
		auto cooldown = SpeechSlot(identity.actorID);
		if (!cooldown) return;
		auto actor = SpeechActor(identity);
		auto pc = PlayerCharacter::GetSingleton();
		auto topic = LookupForm(kAvoidThreatTopic);
		if (!actor || !pc || !topic || topic->typeID != kFormType_TESTopic) return;
		*cooldown = {identity.actorID, kSpeechCooldown};
		s_speechGap = kSpeechGap;
		unsigned generation = s_generation;
		auto item = ((TESTopic*)topic)->CreateDialogueItem(actor, pc, nullptr, nullptr, true);
		if (!item) {
			if (generation == s_generation && s_reports++ < kMaxReports)
				Log("pedestrian avoid: voice actor %08X no eligible AvoidThreat response", identity.actorID);
			return;
		}
		if (generation != s_generation || !SpeechActor(identity)) { item->Destroy(); return; }
		item->FirstResponse();
		auto response = item->GetCurrentResponse();
		if (!response || !response->voiceFileName.m_data || !response->voiceFileName.m_data[0]
			|| response->voiceFileName.m_dataLen >= 512) {
			item->Destroy();
			if (s_reports++ < kMaxReports) Log("pedestrian avoid: voice actor %08X no voice path", identity.actorID);
			return;
		}
		char path[512];
		std::memcpy(path, response->voiceFileName.m_data, response->voiceFileName.m_dataLen);
		path[response->voiceFileName.m_dataLen] = 0;
		unsigned infoID = item->currentTopicInfo ? item->currentTopicInfo->refID : 0;
		unsigned emotion = response->emotionType, intensity = (unsigned)response->emotionValue;
		int textLength = response->responseText.m_dataLen;
		if (s_reports++ < kMaxReports) Log("pedestrian avoid: voice selection actor %08X info %08X text %s file %s",
			identity.actorID, infoID, response->responseText.m_data ? response->responseText.m_data : "", path);
		//the item owns its response strings; release it before actor speech can dispatch callbacks
		item->RunResult(0);
		item->Destroy();
		if (generation != s_generation) return;
		actor = SpeechActor(identity);
		if (!actor) return;
		Sound sound;
		//actor speech supplies lip sync and normal speech-mod hooks; no speaker/listener idle is requested
		float duration = actor->SpeakSoundFunction(path, sound, emotion, intensity, textLength,
			nullptr, nullptr, nullptr, true, false, false, true, false);
		if (generation != s_generation) return;
		if (sound.soundKey != kInvalidSound) s_voiceProbe = {identity.actorID, sound, 0, false};
		if (s_reports++ < kMaxReports) Log("pedestrian avoid: voice actor %08X base %08X car %08X topic AvoidThreat %s handle %08X duration %.2f clearance %.1f tti %.2f route %s",
			identity.actorID, identity.baseID, identity.vehicleID, sound.soundKey == kInvalidSound ? "no-voice" : "requested",
			sound.soundKey, duration, threat.clearance, threat.timeToImpact, route);
	}

	static bool Dodging(Actor* actor, const Entry& e)
	{
		auto anim = actor->GetAnimData();
		return anim && actor->baseProcess->GetCurrentAction() == e.action
			&& (std::uintptr_t)actor->baseProcess->GetCurrentSequence() == e.sequence
			&& (std::uintptr_t)anim->animSequence[AnimData::kSequence_Movement] == e.sequence
			&& (anim->animGroupIDs[AnimData::kSequence_Movement] & 0xFF) == e.group;
	}

	static void Start(unsigned slot, Actor* actor, const EscapePlan& escape, Dodge dodge, unsigned vehicleID = 0, uint64_t yield = 0)
	{
		unsigned flags, group, fallback;
		const char* name;
		switch (dodge) {
		case Dodge::Forward: flags = ActorMover::kMoveFlag_Forward; group = kDodgeForwardGroup; fallback = kFastForwardGroup; name = "DodgeForward"; break;
		case Dodge::Back: flags = ActorMover::kMoveFlag_Backward; group = kDodgeBackGroup; fallback = kFastBackGroup; name = "DodgeBack"; break;
		case Dodge::Left: flags = ActorMover::kMoveFlag_Left; group = kDodgeLeftGroup; fallback = kFastLeftGroup; name = "DodgeLeft"; break;
		case Dodge::Right: flags = ActorMover::kMoveFlag_Right; group = kDodgeRightGroup; fallback = kFastRightGroup; name = "DodgeRight"; break;
		default: return;
		}
		Entry e;
		e.actorID = actor->refID;
		e.baseID = actor->baseForm->refID;
		e.root = (std::uintptr_t)actor->GetRefNiNode();
		e.group = group;
		e.flags = flags;
		e.vehicleID = vehicleID ? vehicleID : s_playerSession.vehRefID;
		e.yield = yield;
		e.start = Position(actor);
		e.destination = escape.destination;
		e.duration += ((e.actorID * 2654435761u) % 1000) / 999.0f * 0.15f;
		unsigned generation = s_generation;
		Cool(e.actorID, 8);
		//the sdk's playanimgroup forces action 14; native dodge uses action 11 and ends itself
		unsigned result = ThisCall<unsigned>(0x894F90, actor, flags);
		actor = Owner(e);
		if (s_generation != generation) {
			if (actor && result == group) {
				e.sequence = (std::uintptr_t)actor->baseProcess->GetCurrentSequence();
				Release(e);
			}
			return;
		}
		if (result != group && actor && Eligible(actor, true)) {
			auto anim = actor->GetAnimData();
			if (anim) {
				//ask the engine to resolve installed variants before forcing a movement group
				unsigned resolved = ThisCall<UInt16>(0x897910, actor, fallback, 0, 0, anim) & 0xFF;
				if (resolved == fallback || resolved == fallback - kFastToWalkGroup) {
					e.group = resolved;
					e.action = kAnimAction_Force_Script_Anim;
					e.flags |= resolved == fallback ? ActorMover::kMoveFlag_Running : ActorMover::kMoveFlag_Walking;
					name = resolved == fallback ? "fast-strafe" : "strafe";
					actor->PlayAnimGroup(fallback);
					actor = Owner(e);
				}
			}
		}
		if (actor) e.sequence = (std::uintptr_t)actor->baseProcess->GetCurrentSequence();
		if (s_generation != generation) { Release(e); return; }
		bool accepted = e.sequence && actor && Eligible(actor, false)
			&& !actor->baseProcess->GetInterruptPackage() && !actor->actorMover->forcedMoveMode && Dodging(actor, e);
		if (accepted) {
			e.mover = (std::uintptr_t)actor->actorMover;
			s_entries[slot] = e;
			//native actor mover consumes animation displacement instead of a stationary path result
			actor->actorMover->ForceMoveMode(e.flags);
		}
		if (s_generation != generation) return;
		if (s_reports++ < kMaxReports) Log("pedestrian avoid: dodge actor %08X base %08X car %08X anim %s group %u flags %u accepted %d native %u duration %.2f tti %.2f checked %.1f dest %.1f %.1f %.1f",
			e.actorID, e.baseID, e.vehicleID, name, e.group, e.flags, accepted, result, e.duration, escape.timeToImpact, escape.distance,
			e.destination.x, e.destination.y, e.destination.z);
	}

	static TESObjectREFR* YieldSource(uint32_t id)
	{
		auto form = LookupForm(id);
		if (!form || !form->GetIsReference() || !RideVehicleRidden(id)) return nullptr;
		auto source = (TESObjectREFR*)form;
		return !source->IsDeleted() && !source->GetDisabled() && source->parentCell && source->GetRefNiNode() ? source : nullptr;
	}

	static YieldOwner* FindYield(const YieldTicket& ticket)
	{
		if (!ticket.serial || ticket.generation != s_generation) return nullptr;
		for (auto& request : s_yields)
			if (request.ticket.serial == ticket.serial
				&& request.ticket.actor == ticket.actor && request.ticket.vehicle == ticket.vehicle) return &request;
		return nullptr;
	}

	YieldObservation ObserveYield(uint32_t vehicle, uint32_t id, const YieldTicket& ticket)
	{
		YieldObservation out;
		auto source = YieldSource(vehicle);
		auto actor = Resolve(id);
		if (!source || !actor || source == actor || !Finite(Position(actor)) || !Eligible(actor, false)
			|| actor->baseProcess->GetInterruptPackage() || (source->parentCell != actor->parentCell && (!source->parentCell->worldSpace || source->parentCell->worldSpace != actor->parentCell->worldSpace))) return out;
		out.generation = s_generation;
		out.vehicleRoot = (uintptr_t)source->GetRefNiNode();
		out.actorRoot = (uintptr_t)actor->GetRefNiNode();
		out.process = (uintptr_t)actor->baseProcess;
		out.mover = (uintptr_t)actor->actorMover;
		out.controller = (uintptr_t)actor->baseProcess->GetCharacterController();
		if (!out.controller) return out;
		if (!ticket.serial) {
			if (Eligible(actor, true)) out.result = YieldResult::Ready;
			return out;
		}
		auto request = FindYield(ticket);
		if (!request || Owner(request->identity) != actor || request->vehicleRoot != out.vehicleRoot
			|| request->process != out.process || request->controller != out.controller || request->mover != out.mover) {
			out.result = YieldResult::Interrupted;
			return out;
		}
		request->idle = 0;
		out.result = request->result;
		const auto& e = request->identity;
		float length = Distance(e.start, e.destination);
		if (length > 0) out.advance = ((actor->position.x - e.start.x) * (e.destination.x - e.start.x)
										  + (actor->position.y - e.start.y) * (e.destination.y - e.start.y))
			/ length;
		return out;
	}

	void CancelYield(const YieldTicket& ticket, bool releaseOwner)
	{
		struct Scope {
			bool previous = s_updating;
			Scope() { s_updating = true; }
			~Scope() { s_updating = previous; }
		} scope;
		auto request = FindYield(ticket);
		if (!request) return;
		for (unsigned i = 0; i < kCapacity; ++i)
			if (s_entries[i].yield == ticket.serial) Finish(i, "yield-cancelled", false);
		request = FindYield(ticket);
		if (request && releaseOwner) *request = {};
	}

	YieldTicket RequestYield(uint32_t vehicle, uint32_t id, bool alternate)
	{
		if (s_updating) return {};
		struct Scope {
			Scope() { s_updating = true; }
			~Scope() { s_updating = false; }
		} scope;
		auto observed = ObserveYield(vehicle, id);
		if (observed.result != YieldResult::Ready) return {};
		auto source = YieldSource(vehicle);
		auto actor = Resolve(id);
		if (!source || !actor || !std::isfinite(source->rotation.z)) return {};
		YieldOwner* owner = nullptr;
		bool ownRetry = false;
		for (auto& request : s_yields) {
			if (request.ticket.actor == id) {
				if (request.ticket.vehicle != vehicle || request.result != YieldResult::Finished
					|| request.identity.root != observed.actorRoot || request.vehicleRoot != observed.vehicleRoot) return {};
				owner = &request;
				ownRetry = true;
				break;
			}
			if (!request.ticket.serial && !owner) owner = &request;
		}
		if (!owner || (!ownRetry && Cooling(id))) return {};
		unsigned slot = 0;
		while (slot < kCapacity && s_entries[slot].actorID) ++slot;
		if (slot == kCapacity) return {};
		float sx = std::cos(source->rotation.z), sy = -std::sin(source->rotation.z);
		Vec from = Position(actor);
		float across = (from.x - source->position.x) * sx + (from.y - source->position.y) * sy;
		float distance = Distance(from, {source->position.x, source->position.y, source->position.z});
		if (!std::isfinite(across) || !std::isfinite(distance) || distance > 1500 || std::fabs(from.z - source->position.z) > 100) return {};
		float side = across < -12 ? -1.0f : across > 12 ? 1.0f
														: (id & 1 ? -1.0f : 1.0f);
		if (ownRetry) side = owner->side;
		if (alternate) side = -side;
		EscapePlan escape{{from.x + sx * side * 200, from.y + sy * side * 200, from.z}, 0, 200};
		Dodge dodge = AlignDodge(from, actor->rotation.z, escape);
		bool clear = dodge != Dodge::None && !RouteRejection(actor, escape);
		if (!clear && !alternate) {
			auto retry = ObserveYield(vehicle, id);
			actor = Resolve(id);
			if (!actor || retry.result != YieldResult::Ready || retry.generation != observed.generation
				|| retry.actorRoot != observed.actorRoot || retry.vehicleRoot != observed.vehicleRoot
				|| retry.process != observed.process || retry.controller != observed.controller || retry.mover != observed.mover
				|| Distance(Position(actor), from) > 1) return {};
			side = -side;
			escape = {{from.x + sx * side * 200, from.y + sy * side * 200, from.z}, 0, 200};
			dodge = AlignDodge(from, actor->rotation.z, escape);
			clear = dodge != Dodge::None && !RouteRejection(actor, escape);
		}
		if (!clear) return {};
		auto current = ObserveYield(vehicle, id);
		actor = Resolve(id);
		if (!actor || current.result != YieldResult::Ready || current.generation != observed.generation
			|| current.actorRoot != observed.actorRoot || current.vehicleRoot != observed.vehicleRoot
			|| current.process != observed.process || current.controller != observed.controller || current.mover != observed.mover
			|| Distance(Position(actor), from) > 1) return {};
		if (++s_yieldSerial == 0) ++s_yieldSerial;
		YieldTicket ticket{vehicle, id, s_generation, s_yieldSerial};
		*owner = {};
		owner->ticket = ticket;
		owner->vehicleRoot = observed.vehicleRoot;
		owner->process = observed.process;
		owner->mover = observed.mover;
		owner->controller = observed.controller;
		owner->result = YieldResult::Moving;
		owner->side = side;
		Start(slot, actor, escape, dodge, vehicle, ticket.serial);
		owner = FindYield(ticket);
		if (!owner) return {};
		if (s_entries[slot].yield != ticket.serial) {
			*owner = {};
			return {};
		}
		owner->identity = s_entries[slot];
		source = YieldSource(vehicle);
		actor = Resolve(id);
		if (!source || !actor || (uintptr_t)source->GetRefNiNode() != observed.vehicleRoot
			|| (uintptr_t)actor->baseProcess != observed.process || (uintptr_t)actor->baseProcess->GetCharacterController() != observed.controller
			|| (uintptr_t)actor->actorMover != observed.mover) {
			CancelYield(ticket);
			return {};
		}
		return ticket;
	}

	void Update(float dt)
	{
		auto ui = InterfaceManager::GetSingleton();
		if (s_updating || !ui || ui->currentMode != 1 || ConsoleIsOpen() || ConfigMenu::IsOpen()
			|| !std::isfinite(dt) || dt <= 0 || dt > 0.5f) return;
		struct Scope { Scope() { s_updating = true; } ~Scope() { s_updating = false; } } scope;
		BankScope bank(&s_playerSession);
		s_timer += dt;
		if (s_timer < kInterval) return;
		float elapsed = s_timer;
		s_timer = 0;
		for (auto& c : s_cooldowns) if (c.remaining > 0) c.remaining -= elapsed;
		for (auto& c : s_speechCooldowns) if (c.remaining > 0) c.remaining -= elapsed;
		if (s_speechGap > 0) s_speechGap -= elapsed;
		if (s_voiceProbe.actorID) {
			s_voiceProbe.age += elapsed;
			//query the audio manager, not the handle's optimistic local play flag
			s_voiceProbe.sound.byte04 = 0;
			s_voiceProbe.observed |= s_voiceProbe.sound.IsPlaying();
			if (s_voiceProbe.observed || s_voiceProbe.age >= 1) {
				if (s_reports++ < kMaxReports) Log("pedestrian avoid: playback actor %08X handle %08X observed %u age %.2f",
					s_voiceProbe.actorID, s_voiceProbe.sound.soundKey, s_voiceProbe.observed, s_voiceProbe.age);
				s_voiceProbe = {};
			}
		}
		unsigned generation = s_generation;
		for (auto& request : s_yields)
			if (request.ticket.serial) {
				request.idle += elapsed;
				if (request.idle > 2) CancelYield(request.ticket);
				if (generation != s_generation) return;
			}
		for (unsigned i = 0; i < kCapacity; ++i) {
			auto& e = s_entries[i];
			if (!e.actorID) continue;
			e.age += elapsed;
			auto actor = Owner(e);
			if (!actor) Finish(i, "actor-unloaded-or-replaced");
			else if (!Eligible(actor, false)) Finish(i, "actor-busy");
			else if (!Forced(actor, e) || actor->baseProcess->GetInterruptPackage()) Finish(i, "movement-replaced");
			else if (!Dodging(actor, e)) Finish(i, "native-finished-or-replaced", actor->baseProcess->GetCurrentAction() != kAnimAction_None);
			else if (!e.yield && (!s_cfg.pedestrianAvoidance || !s_playerSession.driving || e.vehicleID != s_playerSession.vehRefID))
				Finish(i, "drive-ended");
			else if (e.yield) {
				YieldTicket ticket{e.vehicleID, e.actorID, s_generation, e.yield};
				auto result = ObserveYield(ticket.vehicle, ticket.actor, ticket).result;
				if (generation != s_generation) return;
				if (s_entries[i].yield != ticket.serial) continue;
				if (result != YieldResult::Moving) Finish(i, "yield-source-ended");
				else if (s_entries[i].age >= s_entries[i].duration) Finish(i, "burst-ended", false);
			} else if (e.age >= e.duration) Finish(i, "burst-ended", false);
			if (generation != s_generation) return;
		}
		unsigned active = 0, started = 0;
		for (const auto& e : s_entries)
			if (e.actorID && !e.yield) ++active;
		unsigned slot = 0;
		while (slot < kCapacity && s_entries[slot].actorID) ++slot;
		Corridor corridor;
		TESObjectCELL* hullCell = nullptr;
		if (!ReadCorridor(corridor, hullCell)) return;
		auto pm = ProcessManager::Get();
		if (!pm) return;
		unsigned vehicleID = s_playerSession.vehRefID;
		unsigned ids[kActorSnapshotCapacity], count = 0, walked = 0;
		//no animation or speech dispatch while walking the live engine list
		for (auto n = pm->highActors.Head(); n && walked++ < kActorSnapshotCapacity; n = n->next)
			if (n->data) ids[count++] = n->data->refID;
		unsigned first = s_scanOffset;
		s_scanOffset = count ? (first + kCandidatesPerScan) % count : 0;
		for (unsigned i = 0; i < count && i < kCandidatesPerScan; ++i) {
			unsigned id = ids[(first + i) % count];
			bool canMove = slot < kCapacity && active < s_cfg.pedestrianAvoidanceMaxActive;
			bool canSpeak = SpeechSlot(id) != nullptr;
			if (!canMove && !canSpeak) continue;
			auto actor = Resolve(id);
			if (!actor || (actor->parentCell != hullCell && (!hullCell->worldSpace
				|| actor->parentCell->worldSpace != hullCell->worldSpace))) continue;
			//stable per-actor variation avoids a new random decision every scan
			float variation = ((id * 2654435761u) % 1000) / 999.0f;
			Threat threat;
			if (!AssessThreat(corridor, Position(actor), variation, s_cfg.pedestrianScareDistance, threat)
				|| !Eligible(actor, true)) continue;
			canMove = canMove && !Cooling(id);
			if (!canMove && !canSpeak) continue;
			Entry identity;
			identity.actorID = id;
			identity.baseID = actor->baseForm->refID;
			identity.root = (std::uintptr_t)actor->GetRefNiNode();
			identity.vehicleID = s_playerSession.vehRefID;
			const char* route = canMove ? "too-late-or-too-far-sideways" : "movement-busy";
			if (canMove) {
				Cool(id, 2);
				EscapePlan escape;
				if (Predict(corridor, Position(actor), variation, false, escape, s_cfg.pedestrianScareDistance)) {
					Dodge dodge = AlignDodge(Position(actor), actor->rotation.z, escape);
					const char* firstRejection = dodge == Dodge::None ? "dodge-direction" : RouteRejection(actor, escape);
					if (generation != s_generation || vehicleID != s_playerSession.vehRefID) return;
					actor = Owner(identity);
					if (!actor || !Eligible(actor, true)) continue;
					if (!ReadCorridor(corridor, hullCell)) return;
					const char* secondRejection = "not-needed";
					bool clear = !firstRejection;
					if (!clear) {
						secondRejection = "distance-limit";
						if (Predict(corridor, Position(actor), variation, true, escape, s_cfg.pedestrianScareDistance)) {
							dodge = AlignDodge(Position(actor), actor->rotation.z, escape);
							secondRejection = dodge == Dodge::None ? "dodge-direction" : RouteRejection(actor, escape);
							if (generation != s_generation || vehicleID != s_playerSession.vehRefID) return;
							actor = Owner(identity);
							if (!actor || !Eligible(actor, true)) continue;
							if (!ReadCorridor(corridor, hullCell)) return;
							clear = !secondRejection;
						}
					}
					route = clear ? "clear" : firstRejection;
					if (clear) {
						Start(slot, actor, escape, dodge);
						if (generation != s_generation) return;
						if (s_entries[slot].actorID) { ++active; ++started; }
						while (slot < kCapacity && s_entries[slot].actorID) ++slot;
					}
					else if (s_reports++ < kMaxReports) Log("pedestrian avoid: blocked actor %08X tti %.2f clearance %.1f first %s other %s",
						id, threat.timeToImpact, threat.clearance, firstRejection, secondRejection);
					if (generation != s_generation) return;
				}
			}
			if (canSpeak) Speak(identity, threat, route);
			if (generation != s_generation || vehicleID != s_playerSession.vehRefID) return;
			//callbacks can unload cells or end the drive; reacquire the corridor before the next actor
			if (!ReadCorridor(corridor, hullCell)) return;
		}
		if (started && s_reports++ < kMaxReports) Log("pedestrian avoid: batch started %u active %u limit %u",
			started, active, s_cfg.pedestrianAvoidanceMaxActive);
	}
}
