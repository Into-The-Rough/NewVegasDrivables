#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/FlightQuery.h"
#include "drivables/Rotorcraft.h"
#include "drivables/RideApi.h"
#include "nvse/PluginAPI.h"
#include "audio/RotorcraftAudioState.h"
#include "audio/PostLoadFade.h"
#include "dynamics/RotorWash.h"
#include "drivables/RotorWashActors.h"
#include "drivables/ParkedVehicles.h"
#include "dynamics/NacelleDynamics.h"

#include "drivables/HoverBikeFx.h"
#include "drivables/Repulsor.h"
#include "drivables/DriveCamera.h"
#include "dynamics/HoverBikePolish.h"
#include "dynamics/HoverBikeObstacleFx.h"

namespace Drivables::HoverBikeFx {
	struct Entry {
		UInt32 refID = 0, rootIdentity = 0, cellID = 0;
		unsigned dodgeSerial = 0;
		HoverBikePolish::State state;
		NiVector3 point = {}, normal = {0, 0, 1};
		float sample = 0, dustiness = 0, age = 0;
		RotorWash::Surface surface = RotorWash::kNone;
		bool missing = false, contractLogged = false;
	};
	//one occupied fleet plus one cooling fleet; no scene pointers survive a frame
	static Entry s_entries[2 * (kMaxAiSessions + 1)];
	static UInt32 s_discoveryCursor = 0;
	static float s_discoveryWait = 0;

	enum NodeName {
		kJetL,
		kJetR,
		kCoreL,
		kCoreR,
		kBrakeL,
		kBrakeR,
		kHeatL,
		kHeatR,
		kCatchL,
		kCatchR,
		kDodgeL,
		kDodgeR,
		kTrailL,
		kTrailR,
		kWash,
		kAnchor,
		kDust,
		kSpray,
		kWakeL,
		kWakeR,
		kWakeDustL,
		kWakeDustR,
		kWakeSprayL,
		kWakeSprayR
	};

	static NiAVObject* Find(NiAVObject* root, NodeName name)
	{
		if (!root) return nullptr;
		static NiFixedString names[] = {
			NiFixedString::Intern("##JetL"), NiFixedString::Intern("##JetR"),
			NiFixedString::Intern("##JetLCore"), NiFixedString::Intern("##JetRCore"),
			NiFixedString::Intern("##HoverBrakeL"), NiFixedString::Intern("##HoverBrakeR"),
			NiFixedString::Intern("##HoverHeatL"), NiFixedString::Intern("##HoverHeatR"),
			NiFixedString::Intern("##HoverCatchL"), NiFixedString::Intern("##HoverCatchR"),
			NiFixedString::Intern("##HoverDodgeL"), NiFixedString::Intern("##HoverDodgeR"),
			NiFixedString::Intern("##HoverTrailL"), NiFixedString::Intern("##HoverTrailR"),
			NiFixedString::Intern("HoverWash"), NiFixedString::Intern("HoverWashAnchor"),
			NiFixedString::Intern("HoverDust"), NiFixedString::Intern("HoverSpray"),
			NiFixedString::Intern("HoverWakeL"), NiFixedString::Intern("HoverWakeR"),
			NiFixedString::Intern("HoverWakeDustL"), NiFixedString::Intern("HoverWakeDustR"),
			NiFixedString::Intern("HoverWakeSprayL"), NiFixedString::Intern("HoverWakeSprayR")};
		return root->GetObjectByName(&names[name]);
	}

	static bool Finite(const NiVector3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	static void Scale(NiAVObject* node, float value)
	{
		if (!node) return;
		value = (std::max)(.001f, value);
		if (std::fabs(node->m_transformLocal.scale - value) < .001f) return;
		node->m_transformLocal.scale = value;
		NiUpdateData update;
		node->UpdateDownwardPass(update, 0);
	}

	static NiFloatInterpolator* BirthRate(NiAVObject* patch, NodeName name)
	{
		NiAVObject* object = Find(patch, name);
		if (!object || *(UInt32*)object != kVtbl_NiParticleSystem) return nullptr;
		NiTimeController* controller = object->m_controller;
		//the authored first controller is private and constant; never walk a donor chain
		if (!controller || *(UInt32*)controller != kVtbl_NiPSysEmitterCtlr
			|| controller->target != object) return nullptr;
		NiInterpolator* value = ((NiInterpController*)controller)->GetInterpolator(0);
		if (!value || *(UInt32*)value != kVtbl_NiFloatInterpolator) return nullptr;
		auto* rate = (NiFloatInterpolator*)value;
		return rate->data ? nullptr : rate;
	}

	static TESObjectREFR* Resolve(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto* ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	static void Clear(Entry& e)
	{
		TESObjectREFR* ref = Resolve(e.refID);
		NiAVObject* root = ref ? (NiAVObject*)GetVehicleNode(ref) : nullptr;
		for (unsigned name = kJetL; name < kWash; ++name) Scale(Find(root, (NodeName)name), 0);
		NiAVObject* patch = Find(root, kWash);
		if (auto* rate = BirthRate(patch, kDust)) rate->value = 0;
		if (auto* rate = BirthRate(patch, kSpray)) rate->value = 0;
		for (NodeName name : {kWakeDustL, kWakeDustR, kWakeSprayL, kWakeSprayR})
			if (auto* rate = BirthRate(root, name)) rate->value = 0;
		e = Entry();
	}

	static void Sample(TESObjectREFR* ref, TESObjectREFR* proxy, const NiVector3& hub, Entry& e)
	{
		float ground = 0, water = -FLT_MAX, surface = 0;
		int material = -1;
		NiVector3 normal = {0, 0, 1};
		bool complete = false;
		bool hit = ProbeRotorSurface(hub, VehicleFilterInfo(ref, LAYER_CAMERAPICK),
			&ground, &material, ref, proxy ? proxy : ref, &normal, complete);
		e.surface = RotorWash::kNone;
		if (!complete) return;
		bool wet = ProbeWaterHeight(hub, ref->parentCell, water);
		e.surface = RotorWash::Select(hub.z, hit, ground, wet, water, surface);
		e.point = {hub.x, hub.y, surface + 3};
		e.normal = {0, 0, 1};
		e.dustiness = 1;
		if (e.surface == RotorWash::kDust) {
			float length = Finite(normal) ? std::sqrt(normal.x * normal.x
												+ normal.y * normal.y + normal.z * normal.z)
										  : 0;
			if (length < .001f || normal.z / length < .35f) {
				e.surface = RotorWash::kNone;
				return;
			}
			e.normal.SetPS(normal * (1 / length));
			if (material == kHavokWater) {
				e.surface = RotorWash::kWater;
				e.normal = {0, 0, 1};
			} else e.dustiness = LooseGroundMaterial(material) ? 1 : .2f;
		}
	}

	static void Position(NiAVObject* patch, const Entry& e)
	{
		NiTransform inverse;
		patch->m_parent->m_transformWorld.GetInverse(inverse);
		NiMatrix33 surface;
		ThisCall(kAddr_MatrixFromEuler, &surface, std::atan2(e.normal.y, e.normal.z),
			-std::atan2(e.normal.x, std::hypot(e.normal.y, e.normal.z)), 0.0f);
		patch->m_transformLocal.rotate = inverse.rotate;
		patch->m_transformLocal.rotate.MultiplyMatrices(surface);
		patch->m_transformLocal.translate.SetPS((inverse.rotate * e.point.PS())
				* _mm_set_ps1(inverse.scale)
			+ inverse.translate.PS());
		patch->m_transformLocal.scale = inverse.scale;
		NiUpdateData update;
		patch->UpdateDownwardPass(update, 0);
	}

	static VehicleSessionState* Bank(unsigned i)
	{
		return i ? &s_aiSessions[i - 1] : &s_playerSession;
	}

	static bool Active(const VehicleSessionState& b)
	{
		return b.driveActive && UsesHoverBikeThrusters(b.cfg) && !b.passiveMotion;
	}

	static float PlayerDistance(TESObjectREFR* ref, PlayerCharacter* player)
	{
		if (!ref || !player || !ref->parentCell || !player->parentCell
			|| (ref->parentCell != player->parentCell && (!ref->parentCell->worldSpace || ref->parentCell->worldSpace != player->parentCell->worldSpace))) return 10000;
		return std::hypot(std::hypot(ref->position.x - player->position.x,
							  ref->position.y - player->position.y),
			ref->position.z - player->position.z);
	}

	static void DiscoverParked(PlayerCharacter* player, float dt)
	{
		s_discoveryWait -= dt;
		if (s_discoveryWait > 0 || !player) return;
		s_discoveryWait = .5f;
		UInt32 refs[8];
		UInt32 count = OneBody::CopyHullRefsAfter(s_discoveryCursor, refs, 8);
		s_discoveryCursor = count == 8 ? refs[count - 1] : 0;
		for (UInt32 i = 0; i < count; ++i) {
			TESObjectREFR* ref = Resolve(refs[i]);
			if (PlayerDistance(ref, player) > 2000) continue;
			Config* config = ProfileForVehicle(ref);
			if (!config || !UsesHoverBikeThrusters(*config) || !GetVehicleNode(ref)) continue;
			Entry* empty = nullptr;
			bool found = false;
			for (auto& e : s_entries) {
				if (e.refID == refs[i]) {
					found = true;
					break;
				}
				if (!e.refID && !empty) empty = &e;
			}
			if (!found && empty) {
				*empty = Entry();
				empty->refID = refs[i];
			}
		}
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > .2f) return;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		unsigned otherWash = 0;
		for (unsigned i = 0; i <= kMaxAiSessions; ++i) {
			auto* b = Bank(i);
			if (!Active(*b)) continue;
			Entry* empty = nullptr;
			bool found = false;
			for (auto& e : s_entries) {
				if (e.refID == b->vehRefID) {
					found = true;
					break;
				}
				if (!e.refID && !empty) empty = &e;
			}
			if (!found && !empty) {
				for (auto& e : s_entries) {
					bool occupied = false;
					for (unsigned j = 0; j <= kMaxAiSessions; ++j)
						if (Active(*Bank(j)) && Bank(j)->vehRefID == e.refID) occupied = true;
					if (!occupied && (!empty || e.age > empty->age)) empty = &e;
				}
				if (empty) Clear(*empty);
			}
			if (!found && empty) {
				*empty = Entry();
				empty->refID = b->vehRefID;
			}
		}
		DiscoverParked(player, dt);
		for (auto& e : s_entries) {
			if (!e.refID) continue;
			VehicleSessionState* bank = nullptr;
			for (unsigned i = 0; i <= kMaxAiSessions; ++i)
				if (Active(*Bank(i)) && Bank(i)->vehRefID == e.refID) {
					bank = Bank(i);
					break;
				}
			TESObjectREFR* ref = Resolve(e.refID);
			NiAVObject* root = ref ? (NiAVObject*)GetVehicleNode(ref) : nullptr;
			if (!root || !ref->parentCell) {
				Clear(e);
				continue;
			}
			float distance = PlayerDistance(ref, player);
			if (!bank && (distance > 3000 || OneBody::Health(e.refID) <= 0)) {
				Clear(e);
				continue;
			}
			e.age = bank ? 0 : e.age + dt;
			if (e.rootIdentity != (UInt32)root || e.cellID != ref->parentCell->refID) {
				e.rootIdentity = (UInt32)root;
				e.cellID = ref->parentCell->refID;
				e.surface = RotorWash::kNone;
				e.sample = 0;
				e.contractLogged = false;
			}
			NiAVObject* patch = Find(root, kWash);
			NiAVObject* anchor = Find(root, kAnchor);
			NiFloatInterpolator* dust = BirthRate(patch, kDust);
			NiFloatInterpolator* spray = BirthRate(patch, kSpray);
			if (dust) dust->value = 0;
			if (spray) spray->value = 0;
			bool missing = !dust || !spray || !anchor;
			if (!e.contractLogged || missing != e.missing) {
				e.missing = missing;
				e.contractLogged = true;
				Log("hoverbike fx %08X: wash %s", e.refID, missing ? "missing asset contract" : "bound, reactive wake + turn flares");
			}
			HoverBikePolish::Input in;
			in.approachDistance = distance;
			in.parked = !bank && !IsUnoccupiedCoasting(e.refID) && !OneBody::IsBumped(e.refID);
			in.greetingAllowed = player && !s_playerSession.driveActive && !player->isInCombat;
			if (bank) {
				in.running = bank->engineDemand.running && !bank->audio.frame.dismountAudioStarted
					&& !bank->rolloverPose.rollover && !bank->hkRollover.active;
				in.starting = !bank->audio.frame.dismountAudioStarted ? bank->engineDemand.startTimer : 0;
				in.throttle = bank->actions.throttle - bank->actions.reverse;
				in.brake = (std::max)(bank->actions.handbrake, (std::max)(bank->actions.brake, bank->actions.reverse > 0 && bank->planarMotion.speed > 70 ? bank->actions.reverse : 0));
				in.steer = bank->actions.steer;
				in.speed = std::fabs(bank->planarMotion.speed) / 70;
				float vx = bank->flightAuthority ? bank->flight.snap.velocity.x : bank->planarMotion.fvWX / 70;
				float vy = bank->flightAuthority ? bank->flight.snap.velocity.y : bank->planarMotion.fvWY / 70;
				float sine = std::sin(bank->heading), cosine = std::cos(bank->heading);
				in.forwardSpeed = sine * vx + cosine * vy;
				in.rightSpeed = cosine * vx - sine * vy;
				in.yawRate = bank->planarMotion.fSpeedAlpha;
				in.climb = bank->hoverClimbRequested ? 1.0f : 0;
				in.boost = bank->boostActive;
				in.verticalSpeed = bank->flight.snap.velocity.z;
				in.dodge = bank->hoverDodge.active ? (float)bank->hoverDodge.direction : 0;
				auto glide = HoverBikeObstacleFx::Read(bank->flight, bank->flightAuthority, bank->flightCmdValid);
				in.obstacleFx = glide.allowed;
				in.obstacleLift = glide.lift;
				in.repulse = Repulsor::Flash(e.refID);
			}
			bool validPatch = !missing && patch->m_parent
				&& std::isfinite(patch->m_parent->m_transformWorld.scale)
				&& patch->m_parent->m_transformWorld.scale > .001f
				&& Finite(anchor->m_transformWorld.translate);
			bool playerRide = bank == &s_playerSession;
			bool nearby = distance < 3000;
			validPatch = validPatch && nearby && (playerRide || otherWash < 3)
				&& (in.running || in.starting > 0 || e.state.spool > .02f);
			if (validPatch && !playerRide) ++otherWash;
			if (validPatch) {
				const NiVector3& hub = anchor->m_transformWorld.translate;
				e.sample -= dt;
				if (e.sample <= 0 && (in.running || in.starting > 0 || e.state.spool > .02f)) {
					TESObjectREFR* proxy = bank ? Resolve(bank->hkProxyID ? bank->hkProxyID : bank->hkFollowID) : nullptr;
					Sample(ref, proxy, hub, e);
					e.sample = HoverBikePolish::kSampleSeconds;
				}
				in.gap = hub.z - (e.point.z - 3);
				in.support = e.surface != RotorWash::kNone && in.gap >= 0
					&& std::hypot(hub.x - e.point.x, hub.y - e.point.y) <= HoverBikePolish::kMaxSampleTravel;
			}
			HoverBikePolish::Output out = HoverBikePolish::Update(e.state, in, dt);
			Scale(Find(root, kJetL), out.outer[0]);
			Scale(Find(root, kJetR), out.outer[1]);
			Scale(Find(root, kCoreL), out.core[0]);
			Scale(Find(root, kCoreR), out.core[1]);
			Scale(Find(root, kBrakeL), out.brake[0]);
			Scale(Find(root, kBrakeR), out.brake[1]);
			Scale(Find(root, kHeatL), out.heat * .7f);
			Scale(Find(root, kHeatR), out.heat * .55f);
			float downJet = (std::max)(out.liftJet, out.catchJet);
			Scale(Find(root, kCatchL), downJet + out.welcome[0] * .3f);
			Scale(Find(root, kCatchR), downJet + out.welcome[1] * .3f);
			Scale(Find(root, kDodgeL), out.dodge[0]);
			Scale(Find(root, kDodgeR), out.dodge[1]);
			Scale(Find(root, kTrailL), out.trail);
			Scale(Find(root, kTrailR), out.trail);
			float wake = out.wake;
			for (unsigned side = 0; side < 2; ++side) {
				NiAVObject* wakePatch = Find(root, side ? kWakeR : kWakeL);
				auto* wakeDust = BirthRate(wakePatch, side ? kWakeDustR : kWakeDustL);
				auto* wakeSpray = BirthRate(wakePatch, side ? kWakeSprayR : kWakeSprayL);
				if (wakeDust) wakeDust->value = 0;
				if (wakeSpray) wakeSpray->value = 0;
				if (!bank || !wakePatch || !wakePatch->m_parent || !wakeDust || !wakeSpray
					|| !validPatch || !in.support || wake < .001f
					|| !std::isfinite(wakePatch->m_parent->m_transformWorld.scale)
					|| wakePatch->m_parent->m_transformWorld.scale < .001f) continue;
				Entry at = e;
				float right = out.wakeRight + (side ? out.wakeWidth : -out.wakeWidth);
				float dx = std::cos(bank->heading) * right + std::sin(bank->heading) * out.wakeForward;
				float dy = -std::sin(bank->heading) * right + std::cos(bank->heading) * out.wakeForward;
				if (!std::isfinite(dx) || !std::isfinite(dy)) continue;
				at.point.x += dx;
				at.point.y += dy;
				at.point.z -= (e.normal.x * dx + e.normal.y * dy) / e.normal.z;
				Position(wakePatch, at);
				if (e.surface == RotorWash::kWater) wakeSpray->value = 40 * out.wash * wake;
				else wakeDust->value = 36 * out.wash * wake * e.dustiness;
			}
			if (validPatch && in.support && out.wash > .001f) {
				Position(patch, e);
				if (e.surface == RotorWash::kWater) spray->value = 45 * out.wash * (1 - wake * .8f);
				else dust->value = 38 * out.wash * e.dustiness * (1 - wake * .8f);
			}
			if (out.recognised) {
				PlayOneShotVol("Data\\Sound\\fx\\drivables\\hoverbike\\recognition.wav",
					.3f * HoverDynamics::Clamp(1 - distance / 500, 0, 1), &ref->position);
				Log("hoverbike fx %08X: approach recognition", e.refID);
			}
			if (bank && out.boostStart) {
				BankScope scope(bank);
				PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\hoverbike\\boost_blast.wav", .7f);
				TriggerCameraShake(.22f, .22f, -.65f, 0);
				Log("hoverbike fx %08X: boost catch, charge %.1f", e.refID, bank->boostCharge);
			}
			if (out.caught) Log("hoverbike fx %08X: turbine caught", e.refID);
			if (bank && bank->hoverDodge.serial != e.dodgeSerial) {
				e.dodgeSerial = bank->hoverDodge.serial;
				if (bank->hoverDodge.active) {
					BankScope scope(bank);
					PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\hoverbike\\boost_blast.wav", .4f);
				}
			}
		}
	}

	void Reset()
	{
		for (auto& e : s_entries)
			if (e.refID) Clear(e);
		s_discoveryCursor = 0;
		s_discoveryWait = 0;
	}
}
