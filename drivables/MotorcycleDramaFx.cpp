#include "internal/prefix.h"
#include "drivables/MotorcycleDramaFx.h"
#include "drivables/SessionLimits.h"
#include "drivables/SceneApi.h"
#include "drivables/SceneQueries.h"
#include "drivables/WheelClearanceQueries.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/MotorcycleContact.h"
#include "drivables/MaterialApi.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::MotorcycleDramaFx
{
	struct Light {
		NiPointLight* node = nullptr;
		UInt32 scene = 0;
		float queueGrace = 0, refresh = 0;
		bool visible = false;
	};
	//one owned source per fixed session slot; scene queues own their lighting data
	static Light s_lights[kMaxAiSessions + 1];
	static Light* CurrentLight(unsigned slot)
	{
		return slot <= kMaxAiSessions ? &s_lights[slot] : nullptr;
	}
	void HideLight(unsigned lightSlot)
	{
		Light* light = CurrentLight(lightSlot);
		if (!light || !light->node || !light->visible) return;
		light->node->Hide();
		light->visible = false;
		if (auto* scene = ShadowSceneNode::GetSingleton())
			if (auto* data = scene->FindPointLight(light->node)) scene->UpdateQueuedLight(data);
	}
	static void FlashLight(unsigned lightSlot, NiAVObject* outlet, float strength, float dt)
	{
		Light* light = CurrentLight(lightSlot);
		if (!light) return;
		light->queueGrace -= dt;
		light->refresh -= dt;
		if (!outlet || strength <= 0) { HideLight(lightSlot); return; }
		if (!light->node) {
			light->node = NiPointLight::Create();
			if (!light->node) return;
			auto* node = light->node;
			//retain the source across scene queues; all writes fit the vanilla 0xfc allocation
			InterlockedIncrement(&node->m_uiRefCount);
			node->m_flags |= NiAVObject::kNiFlag_DisplayObject
				| NiAVObject::kNiFlag_IsPointLight | NiAVObject::kNiFlag_DoneInitLights;
			node->ambientColor = {0,0,0};
			node->diffuseColor = {1,.3f,.05f};
			node->radius0E4 = 1;
			node->baseLight = nullptr;
			node->obj0EC = nullptr;
			node->resetTraits = false;
			node->extraFlags = 0;
		}
		auto* node = light->node;
		const auto& transform = outlet->m_transformWorld;
		NiVector3 at = {transform.translate.x + 10 * transform.rotate.cr[0][2],
			transform.translate.y + 10 * transform.rotate.cr[1][2],
			transform.translate.z + 10 * transform.rotate.cr[2][2]};
		node->LocalTranslate() = at;
		node->WorldTranslate() = at;
		node->fadeValue = 1.5f * strength;
		node->radius = 80 + 50 * strength;
		node->Show();
		if (!light->visible) light->refresh = 0;
		light->visible = true;
		if (light->refresh > 0) return;
		light->refresh = .06f;
		auto* scene = ShadowSceneNode::GetSingleton();
		if (!scene) return;
		if (light->scene != (UInt32)scene) { light->scene = (UInt32)scene; light->queueGrace = 0; }
		if (auto* data = scene->FindPointLight(node)) scene->UpdateQueuedLight(data);
		else if (light->queueGrace <= 0) {
			scene->QueuePointLight(node, true);
			light->queueGrace = 1;
		}
	}
	static NiAVObject* Find(NiAVObject* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}
	static void Emit(NiAVObject* root, const char* name, float births)
	{
		NiAVObject* object = Find(root, name);
		if (!object || (*(UInt32*)object != kVtbl_NiParticleSystem
			&& *(UInt32*)object != kVtbl_BSStripParticleSystem)) return;
		NiTimeController* controller = object->m_controller;
		if (!controller || *(UInt32*)controller != kVtbl_NiPSysEmitterCtlr
			|| controller->target != object) return;
		NiInterpolator* value = ((NiInterpController*)controller)->GetInterpolator(0);
		if (!value || *(UInt32*)value != kVtbl_NiFloatInterpolator) return;
		auto* rate = (NiFloatInterpolator*)value;
		//0xa3c6d0 consumes this cached value only while keyed data is absent
		if (!rate->data) rate->value = births;
	}
	void Reset(State& state, const Binding& binding, NiAVObject* root)
	{
		HideLight(binding.lightSlot);
		state.policy = {};
		state.root = root;
		state.backfireOutlet = Find(root, "MotorcycleBackfireL") != nullptr;
		binding.scrapeRetry = 0;
		SoundPlayback::StopLoopHandle(!binding.audio.ai, binding.scrapeSound);
		for (const char* name : {"MotorcycleBackfireL", "MotorcycleBackfireR",
			"MotorcycleSparksL", "MotorcycleSparksR"}) Emit(root, name, 0);
	}
	bool PrepareFrame(State& state, const Binding& binding, TESObjectREFR* vehicle, float dt)
	{
		NiAVObject* root = (NiAVObject*)GetVehicleNode(vehicle);
		if (!std::isfinite(dt) || dt <= 0) { Reset(state, binding, root); return false; }
		if (state.root != root) Reset(state, binding, root);
		return true;
	}
	void Present(State& owner, const Binding& binding, TESObjectREFR* vehicle,
		const MotorcycleDrama::Input& input, const ContactState& contact, const float& engineRPM)
	{
		NiAVObject* root = owner.root;
		float dt = input.dt;
		auto& state = owner.policy;
		auto out = MotorcycleDrama::Step(state, input);
		Emit(root, "MotorcycleBackfireL", out.flame * 120);
		Emit(root, "MotorcycleBackfireR", out.flame * 120);
		FlashLight(binding.lightSlot, out.flame > 0 ? Find(root, "DrvBackfireL") : nullptr, out.flame, dt);
		if (out.shot > 0 && owner.backfireOutlet) {
			const char* cue = out.shot > .8f
				? "Data\\Sound\\fx\\drivables\\motorcycle\\drama\\bang.wav"
				: "Data\\Sound\\fx\\drivables\\motorcycle\\drama\\pop.wav";
			//the ridden bike uses the same listener-relative route as its engine and tyres.
			SoundPlayback::PlayAttachedVehicleSound(binding.audio, cue, out.shot);
			Log("motorcycle backfire %08X: work %.2f strength %.2f release %u rpm %.0f",
				vehicle->refID, state.work, out.shot, out.release, engineRPM);
		}
		float scrape = 0;
		const char* metals[] = {"DrvScrapeMetalL", "DrvScrapeMetalR"};
		const char* sources[] = {"DrvScrapeSourceL", "DrvScrapeSourceR"};
		const char* sparks[] = {"MotorcycleSparksL", "MotorcycleSparksR"};
		bool eligible = input.active && contact.havokLive && contact.havokBody
			&& !contact.airborne && input.speed > 3;
		UInt32 filter = eligible ? VehicleFilterInfo(vehicle, LAYER_CAMERAPICK) : 0;
		float water = 0;
		bool wet = eligible && SceneQueries::ProbeWaterHeight(vehicle->position, vehicle->parentCell, water);
		for (unsigned i = 0; i < 2; ++i) {
			float strength = 0;
			NiAVObject* metal = eligible ? Find(root, metals[i]) : nullptr;
			NiAVObject* source = metal ? Find(root, sources[i]) : nullptr;
			NiVector3 point;
			if (source && source->m_parent && MotorcycleContact::Support(metal, {0,0,1}, point)) {
				for (unsigned pass = 0; pass < 2; ++pass) {
					float ground = 0;
					GroundContactTrace trace;
					strength = 0;
					if (!ProbeVisualWheelSupport(point.x, point.y, vehicle->position.z + 40,
						filter, &ground, vehicle, PlayerCharacter::GetSingleton(), &trace) || !trace.valid) break;
					NiVector3 plane = {point.x, point.y, ground};
					NiVector3 normal = trace.normal;
					float length = sqrtf(normal.x*normal.x + normal.y*normal.y + normal.z*normal.z);
					if (!std::isfinite(length) || length < .01f) break;
					normal.x /= length; normal.y /= length; normal.z /= length;
					if (!MotorcycleContact::Support(metal, normal, point)) break;
					float gap = (point.x-plane.x)*normal.x + (point.y-plane.y)*normal.y
						+ (point.z-plane.z)*normal.z;
					UInt8 surface = trace.material >= 0 ? SurfaceClass(trace.material) : 0;
					strength = MotorcycleDrama::Scrape(gap, normal.z, input.speed,
						surface == 1 || surface == 2, !wet || water < point.z);
					if (pass == 1 && strength > 0) {
						point.x += normal.x * (.3f-gap);
						point.y += normal.y * (.3f-gap);
						point.z += normal.z * (.3f-gap);
					}
				}
				if (strength > 0) {
					const auto& parent = source->m_parent->m_transformWorld;
					NiVector3 delta = {point.x-parent.translate.x, point.y-parent.translate.y,
						point.z-parent.translate.z};
					const auto& r = parent.rotate.cr;
					if (std::isfinite(parent.scale) && parent.scale > .001f) {
						source->LocalTranslate() = {
							(r[0][0]*delta.x+r[1][0]*delta.y+r[2][0]*delta.z)/parent.scale,
							(r[0][1]*delta.x+r[1][1]*delta.y+r[2][1]*delta.z)/parent.scale,
							(r[0][2]*delta.x+r[1][2]*delta.y+r[2][2]*delta.z)/parent.scale};
						UpdateSceneObject((UInt8*)source);
					}
					else strength = 0;
				}
			}
			Emit(root, sparks[i], strength * 150);
			if (strength > scrape) scrape = strength;
		}
		auto& sound = binding.scrapeSound;
		binding.scrapeRetry -= dt;
		if (scrape > .01f && sound.soundKey == 0xFFFFFFFF && binding.scrapeRetry <= 0) {
			binding.scrapeRetry = 2;
			SoundPlayback::StartLoopFile(binding.audio, &sound, "Data\\Sound\\fx\\drivables\\motorcycle\\drama\\scrape_lp.wav", 0);
			Log("motorcycle scrape %08X: contact %.2f speed %.2f", vehicle->refID, scrape, input.speed);
		}
		if (scrape > .01f) SoundPlayback::SetLoopVolDb(binding.audio, sound, -24 + 16 * scrape);
		else SoundPlayback::StopLoopHandle(!binding.audio.ai, sound);
	}
}
