#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameEffects.h"
#include "nvse/GameProcess.h"
#include "VehicleDamageVisuals.h"
#include "VehicleDamageFx.h"
#include "Config.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "Log.h"
#include <map>
#include <vector>
#include <cmath>

namespace Drivables::DamageVisuals
{
	constexpr UInt32 kVehicleSmokeLight = 0x0005F9B8;
	constexpr UInt32 kVehicleSmokeHeavy = 0x0005B145;
	constexpr UInt32 kVehicleWreckFlames = 0x0005F9B6;
	constexpr UInt32 kInitTempEffectVtableOffset = 0xC4;
	constexpr UInt32 kFormHeapAllocate = 0x401000;
	constexpr UInt32 kFormHeapFree = 0x401030;
	//the particle shader animates its sheet per particle, the sheets are the leartes explosion pack
	constexpr const char* kFlameSheet = "drivables\\particles\\leartes_fire.dds";
	constexpr const char* kSmokeSheet = "drivables\\particles\\leartes_smoke.dds";

	static void SetGameString(String& target, const char* text)
	{
		UInt32 length = (UInt32)strlen(text);
		if (target.m_data) CdeclCall<void>(kFormHeapFree, target.m_data);
		target.m_data = CdeclCall<char*>(kFormHeapAllocate, length + 1);
		if (!target.m_data) { target.m_dataLen = target.m_bufLen = 0; return; }
		memcpy(target.m_data, text, length + 1);
		target.m_dataLen = (UInt16)length;
		target.m_bufLen = (UInt16)length;
	}

	static void ConfigureVehicleSheet(TESEffectShader* shader, const char* sheet, UInt32 columns, UInt32 rows)
	{
		SetGameString(shader->particleShaderTexture.ddsPath, sheet);
		shader->shaderData.textureCountU = columns;
		shader->shaderData.textureCountV = rows;
	}

	static void ConfigureVehicleFlames(EffectShaderData& data)
	{
		constexpr UInt8 kNoMembrane = 1;
		constexpr UInt8 kNoParticles = 8;
		data.flags = (data.flags | kNoMembrane) & ~kNoParticles;
		//native addon flames attach to collision nodes; container hulls emit from surfaces
		data.addonModels = nullptr;
		data.particleBirthRampUpTime = 0.15f;
		data.particleBirthFullTime = 0;
		data.particleBirthRampDownTime = 0.3f;
		data.particleBirthFullRatio = 96;
		data.particleBirthPersistRatio = 96;
		data.particleLifetime = 0.8f;
		data.particleLifetimeVar = 0.15f;
		data.particleInitSpeedAlongNormal = 8;
		data.particleInitSpeedAlongNormalVar = 8;
		data.particleAccelAlongNormal = 0;
		data.initialVelocity = {0, 0, 45};
		data.acceleration = {0, 0, 35};
		data.scaleKey1 = 38;
		data.scaleKey2 = 10;
		data.scaleKey1Time = 0.1f;
		data.scaleKey2Time = 1;
		data.colorKey1Alpha = 0;
		data.colorKey2Alpha = 1;
		data.colorKey3Alpha = 0;
		data.colorKey1Time = 0;
		data.colorKey2Time = 0.2f;
		data.colorKey3Time = 1;
	}

	static TESEffectShader* VehicleEffectShader(UInt32 formID)
	{
		TESForm* form = LookupForm(formID);
		if (!form || form->typeID != kFormType_TESEffectShader) return nullptr;
		//private copies outlive every native effect, so the vanilla records stay untouched
		static std::map<UInt32, TESEffectShader*> copies;
		auto found = copies.find(formID);
		if (found != copies.end()) return found->second;
		TESEffectShader* copy = (TESEffectShader*)TESForm::CreateFormByType(kFormType_TESEffectShader);
		if (!copy) return nullptr;
		copy->CopyFrom(form);
		copy->SetRefID(0, false);
		if (formID == kVehicleWreckFlames) {
			ConfigureVehicleFlames(copy->shaderData);
			ConfigureVehicleSheet(copy, kFlameSheet, 2, 2);
			Log("vehicle flames: private particle shader, target %.0f particles lifetime %.2f size %.0f/%.0f sheet %s",
				copy->shaderData.particleBirthPersistRatio, copy->shaderData.particleLifetime,
				copy->shaderData.scaleKey1, copy->shaderData.scaleKey2, (copy->particleShaderTexture.ddsPath.m_data ? copy->particleShaderTexture.ddsPath.m_data : ""));
		}
		else {
			ConfigureVehicleSheet(copy, kSmokeSheet, 2, 2);
			Log("vehicle smoke: private particle shader %08X sheet %s", formID, (copy->particleShaderTexture.ddsPath.m_data ? copy->particleShaderTexture.ddsPath.m_data : ""));
		}
		copies[formID] = copy;
		return copy;
	}

	static bool PlayVehicleEffectShader(TESObjectREFR* target, UInt32 formID,
		float duration)
	{
		TESEffectShader* shader = VehicleEffectShader(formID);
		NiNode* root = target ? target->GetRefNiNode() : nullptr;
		if (!target || !target->parentCell || !root || !shader)
			return false;
		MagicShaderHitEffect* effect = Ni_Alloc<MagicShaderHitEffect>();
		if (!effect) return false;
		effect = ThisCall<MagicShaderHitEffect*>(0x81F580, effect, target,
			shader, duration); //MagicShaderHitEffect::MagicShaderHitEffect
		typedef bool (__thiscall* InitEffect)(MagicShaderHitEffect*);
		typedef void (__thiscall* DestroyEffect)(MagicShaderHitEffect*, bool);
		UInt32* vtable = *(UInt32**)effect;
		bool initialized = ((InitEffect)vtable[kInitTempEffectVtableOffset / 4])(effect);
		UInt32 originalSources = 0, boundSources = 0;
		if (initialized && !effect->shaderProps.Empty()) {
			NiFixedString name = NiFixedString::Intern("Body");
			NiAVObject* body = root->GetObjectByName(&name);
			for (UInt32 i = 0; i < effect->shaderProps.Size(); ++i) {
				ParticleShaderProperty* prop = effect->shaderProps[i];
				if (!prop) continue;
				originalSources += prop->emitterGeometry.Size();
				//native collection skips bip01, which contains the fleet's entire visual rig
				if (body && prop->emitterMode == ParticleShaderProperty::kEmitFromGeometry)
					prop->SetEmitterGeometry(body);
				boundSources += prop->emitterGeometry.Size();
			}
		}
		if (formID == kVehicleWreckFlames) {
			static UInt32 logs = 0;
			if (logs++ < 32)
				Log("vehicle flames: %08X init %u particle systems %u node %p sources %u->%u", target->refID,
					initialized ? 1u : 0u, effect->shaderProps.Size(), effect->shaderNode,
					originalSources, boundSources);
			initialized = initialized && boundSources && effect->shaderNode;
		}
		if (!initialized) {
			((DestroyEffect)vtable[0])(effect, true);
			return false;
		}
		ThisCall<void>(0x973FD0, ProcessManager::Get(), effect); //ProcessManager::AddTempEffect
		return true;
	}

	static void StopVehicleEffectShader(TESObjectREFR* target, UInt32 formID)
	{
		TESEffectShader* shader = VehicleEffectShader(formID);
		if (target && shader)
			ThisCall<void>(0x974A50, ProcessManager::Get(), target, shader);
	}

	static bool PlayVehicleWreckFlames(TESObjectREFR* target)
	{
		return PlayVehicleEffectShader(target, kVehicleWreckFlames, 24.0f);
	}

	namespace ExposedEngineFx
	{
		struct State
		{
			NiNode* root = nullptr;
			NiAVObject* anchor = nullptr;
			NiAVObject* emitter = nullptr;
			VehicleDamageFx::ExposedEngineSmokeState presentation;
			UInt32 touchedFrame = 0;
			bool capable = false;
			bool enabled = false;
			bool engineOn = false;
			float healthFraction = 1.0f;
		};

		static std::map<UInt32, State> s_states;
		static void Apply(State& state, float scale);

		static UInt32 Key(TESObjectREFR* veh)
		{
			if (!veh) return 0;
			if (OneBody::IsHull(veh->refID)) return veh->refID;
			UInt32 hull = OneBody::HullFor(veh->refID);
			return hull ? hull : veh->refID;
		}

		static NiAVObject* Find(UInt8* root, const char* name)
		{
			return root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(root, name) : nullptr;
		}

		static State& Resolve(TESObjectREFR* veh, UInt8* root)
		{
			UInt32 key = Key(veh);
			State& state = s_states[key];
			if (state.root == (NiNode*)root) return state;
			state = State();
			state.root = (NiNode*)root;
			state.anchor = Find(root, "##ExposedEngineSmoke");
			state.emitter = Find((UInt8*)state.anchor, "EngineSmoke");
			state.capable = state.anchor && state.emitter;
			if (state.capable)
				Log("engine smoke: bound %08X", key);
			return state;
		}

		static bool Touch(TESObjectREFR* veh, UInt8* root, bool enabled,
			bool engineOn, float healthFraction, UInt32 frame)
		{
			if (!veh || !root) return false;
			State& state = Resolve(veh, root);
			state.touchedFrame = frame;
			if (!state.capable) return false;
			if (!enabled) {
				VehicleDamageFx::ClearExposedEngineSmoke(state.presentation);
				Apply(state, 0);
			}
			state.enabled = enabled;
			state.engineOn = engineOn;
			state.healthFraction = healthFraction;
			return true;
		}

		static bool HitEngine(const State& state, const NiVector3& position,
			NiVector3& local)
		{
			NiVector3 delta = {
				position.x - state.anchor->m_transformWorld.translate.x,
				position.y - state.anchor->m_transformWorld.translate.y,
				position.z - state.anchor->m_transformWorld.translate.z
			};
			local = WorldDeltaToLocal(state.anchor, delta);
			return VehicleDamageFx::ExposedEngineHit(local.x, local.y, local.z);
		}

		static void Impact(TESObjectREFR* veh, const NiVector3& position,
			float strength, UInt32 frame, const ImpactAccess& access)
		{
			if (!veh || !(strength > 0)) return;
			Config* config = access.profile(veh);
			if (!config || !config->damageFx || !IsMotorized(*config)) return;
			UInt8* root = GetVehicleNode(veh);
			if (!root) return;
			State& state = Resolve(veh, root);
			if (!state.capable) return;
			NiVector3 local;
			if (!HitEngine(state, position, local)) return;
			state.enabled = true;
			state.healthFraction = access.healthFraction(veh);
			state.touchedFrame = frame;
			VehicleDamageFx::TriggerExposedEngineImpact(state.presentation, strength);
			Log("engine smoke: impact %08X strength %.2f local %.0f/%.0f/%.0f",
				Key(veh), strength, local.x, local.y, local.z);
		}

		static void Apply(State& state, float scale)
		{
			if (!state.emitter
				|| fabsf(state.emitter->m_transformLocal.scale - scale) < 0.0001f)
				return;
			state.emitter->m_transformLocal.scale = scale;
			UpdateSceneObject((UInt8*)state.emitter);
		}

		static TESObjectREFR* ResolveRef(UInt32 refID)
		{
			TESForm* form = LookupForm(refID);
			return form && (form->IsActor()
				|| form->typeID == kFormType_TESObjectREFR)
				? (TESObjectREFR*)form : nullptr;
		}

		static void Clear(TESObjectREFR* veh)
		{
			if (!veh) return;
			UInt32 key = Key(veh);
			auto found = s_states.find(key);
			if (found == s_states.end()) return;
			UInt8* root = GetVehicleNode(veh);
			if (root && found->second.root == (NiNode*)root)
				Apply(found->second, 0);
			s_states.erase(found);
		}

		static void Update(float dt, UInt32 frame)
		{
			for (auto it = s_states.begin(); it != s_states.end();) {
				State& state = it->second;
				if (!state.capable) {
					if (frame - state.touchedFrame > 600)
						it = s_states.erase(it);
					else ++it;
					continue;
				}
				bool active = state.presentation.scale > 0
					|| state.presentation.impact > 0
					|| (state.enabled && state.engineOn
						&& state.healthFraction <= 0.5f);
				if (!active) {
					if (frame - state.touchedFrame > 600)
						it = s_states.erase(it);
					else ++it;
					continue;
				}
				TESObjectREFR* veh = ResolveRef(it->first);
				UInt8* root = GetVehicleNode(veh);
				if (!veh || root != (UInt8*)state.root) {
					it = s_states.erase(it);
					continue;
				}
				VehicleDamageFx::ExposedEngineSmokeInput input;
				input.dt = dt;
				input.enabled = state.enabled;
				input.engineOn = state.engineOn;
				input.healthFraction = state.healthFraction;
				Apply(state, VehicleDamageFx::UpdateExposedEngineSmoke(
					state.presentation, input));
				++it;
			}
		}

		static void Reset()
		{
			for (auto& entry : s_states) {
				TESObjectREFR* veh = ResolveRef(entry.first);
				UInt8* root = GetVehicleNode(veh);
				if (root && root == (UInt8*)entry.second.root)
					Apply(entry.second, 0);
			}
			s_states.clear();
		}
	}

	struct VehicleDamageSmokeState
	{
		NiNode* root;
		UInt8 stage;
	};

	static std::map<UInt32, VehicleDamageSmokeState> s_vehicleDamageSmoke;
	static void StopVehicleDamageSmoke(TESObjectREFR* veh)
	{
		if (!veh) return;
		StopVehicleEffectShader(veh, kVehicleSmokeLight);
		StopVehicleEffectShader(veh, kVehicleSmokeHeavy);
		s_vehicleDamageSmoke.erase(veh->refID);
	}
	void UpdateSmoke(TESObjectREFR* veh, bool enabled, float healthFraction,
		bool engineOn, UInt32 frame)
	{
		UInt8 desired = VehicleDamageFx::SmokeStage(enabled, healthFraction);
		if (ExposedEngineFx::Touch(veh, GetVehicleNode(veh), enabled,
			engineOn, healthFraction, frame))
			desired = 0;
		NiNode* root = veh ? veh->GetRefNiNode() : nullptr;
		auto found = veh ? s_vehicleDamageSmoke.find(veh->refID)
			: s_vehicleDamageSmoke.end();
		bool hadSmoke = found != s_vehicleDamageSmoke.end();
		if (!root) {
			if (veh) StopVehicleDamageSmoke(veh);
			return;
		}
		if (hadSmoke
			&& found->second.root == root && found->second.stage == desired) return;
		if (hadSmoke) StopVehicleDamageSmoke(veh);
		if (!desired) {
			//only a real transition logs, a smokeless vehicle passes here every tick
			if (hadSmoke)
				Log("damage smoke %08X off", veh->refID);
			return;
		}
		bool light = PlayVehicleEffectShader(veh, kVehicleSmokeLight, -1.0f);
		bool heavy = desired < 2
			|| PlayVehicleEffectShader(veh, kVehicleSmokeHeavy, -1.0f);
		if (light && heavy) {
			s_vehicleDamageSmoke[veh->refID] = {root, desired};
			Log("damage smoke %08X stage %u hp %.3f", veh->refID,
				desired, healthFraction);
		}
		else {
			StopVehicleDamageSmoke(veh);
			s_vehicleDamageSmoke[veh->refID] = {root, desired};
			Log("damage smoke %08X stage %u failed", veh->refID, desired);
		}
	}
	static void StopAllVehicleDamageSmoke()
	{
		while (!s_vehicleDamageSmoke.empty()) {
			UInt32 refID = s_vehicleDamageSmoke.begin()->first;
			TESForm* form = LookupForm(refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (veh) StopVehicleDamageSmoke(veh);
			else s_vehicleDamageSmoke.erase(refID);
		}
	}
	struct PendingWreckFlames
	{
		UInt32 refID;
		UInt32 attempts;
	};

	static std::vector<PendingWreckFlames> s_pendingWreckFlames;
	static void UpdatePendingWreckFlames()
	{
		for (auto it = s_pendingWreckFlames.begin(); it != s_pendingWreckFlames.end();) {
			TESForm* form = LookupForm(it->refID);
			TESObjectREFR* wreck = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (wreck && PlayVehicleWreckFlames(wreck)) {
				it = s_pendingWreckFlames.erase(it);
				continue;
			}
			if (!wreck || ++it->attempts >= 120) {
				Log("wreck flames failed for %08X", it->refID);
				it = s_pendingWreckFlames.erase(it);
			}
			else ++it;
		}
	}

	bool PlayFlames(TESObjectREFR* veh, float duration) { return PlayVehicleEffectShader(veh, kVehicleWreckFlames, duration); }
	bool PlayWreckFlames(TESObjectREFR* veh) { return PlayVehicleWreckFlames(veh); }
	void StopFlames(TESObjectREFR* veh) { StopVehicleEffectShader(veh, kVehicleWreckFlames); }
	void StopSmoke(TESObjectREFR* veh) { StopVehicleDamageSmoke(veh); }
	void ForgetSmoke(UInt32 id) { s_vehicleDamageSmoke.erase(id); }
	void StopAllSmoke() { StopAllVehicleDamageSmoke(); }
	void QueueFlames(UInt32 id) { s_pendingWreckFlames.push_back({id, 0}); }
	void UpdatePendingFlames() { UpdatePendingWreckFlames(); }
	void ResetPendingFlames() { s_pendingWreckFlames.clear(); }
	void Impact(TESObjectREFR* veh, const NiVector3& position, float strength,
		UInt32 frame, const ImpactAccess& access)
	{
		ExposedEngineFx::Impact(veh, position, strength, frame, access);
	}
	void ClearEngine(TESObjectREFR* veh) { ExposedEngineFx::Clear(veh); }
	void UpdateEngines(float dt, UInt32 frame) { ExposedEngineFx::Update(dt, frame); }
	void ResetEngines() { ExposedEngineFx::Reset(); }
}
