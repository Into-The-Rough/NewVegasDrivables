#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/HotPipe.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "audio/CueApi.h"
#include "dynamics/HotPipePolicy.h"
#include "internal/class_vtbls.h"
#include <cmath>
#include <cstdlib>

namespace Drivables::HotPipe {
	constexpr const char* kShells[2] = {"DrvExhaustPipe01", "DrvExhaustPipe02"};
	constexpr const char* kTickFolder = "Data\\Sound\\fx\\drivables\\motorcycle\\hotpipe\\";
	constexpr float kTickRange = 1600.0f;
	constexpr float kLogPeriod = 2.0f;

	struct Entry {
		UInt32 refID = 0;
		float heat = 0, tick = 0, logClock = 0, lastRed = 0;
		bool ridden = false, running = false, logged = false;
	};

	//one ridden bike and a few cooling in the cell, no scene pointers survive a frame
	static Entry s_entries[8];
	static float s_clock;

	static TESObjectREFR* Resolve(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto* ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	static NiMaterialProperty* Material(NiGeometry* geometry)
	{
		if (!geometry) return nullptr;
		NiMaterialProperty* material = geometry->materialProp;
		if (material && *(UInt32*)material == kVtbl_NiMaterialProperty) return material;
		for (auto iter = geometry->m_propertyList.Begin(); iter; ++iter) {
			NiProperty* property = *iter;
			if (property && *(UInt32*)property == kVtbl_NiMaterialProperty) return (NiMaterialProperty*)property;
		}
		return nullptr;
	}

	static NiGeometry* Shell(NiAVObject* root, unsigned index)
	{
		static NiFixedString keys[2] = {NiFixedString::Intern(kShells[0]), NiFixedString::Intern(kShells[1])};
		NiAVObject* object = root ? root->GetObjectByName(&keys[index]) : nullptr;
		return object ? object->GetNiGeometry() : nullptr;
	}

	static Entry* Find(UInt32 refID, bool create)
	{
		Entry* empty = nullptr;
		for (auto& e : s_entries) {
			if (e.refID == refID) return &e;
			if (!e.refID && !empty) empty = &e;
		}
		if (!create || !empty) return nullptr;
		*empty = Entry();
		empty->refID = refID;
		return empty;
	}

	void Ride(TESObjectREFR* vehicle, const Config& config, bool engineOn, float rpm, float throttle,
		float speed, float dt)
	{
		if (!vehicle || !config.hotPipe) return;
		Entry* e = Find(vehicle->refID, true);
		if (!e) return;
		float rpm01 = HotPipePolicy::RPM01(rpm, config.engineIdleRPM, config.engineRedlineRPM);
		float demand = HotPipePolicy::Demand(engineOn, rpm01, throttle);
		e->heat = HotPipePolicy::Step(e->heat, demand, config.hotPipeHeatTime, speed, dt);
		e->ridden = true;
		e->running = engineOn;
	}

	static void Light(Entry& e, NiAVObject* root, float shimmer, bool& found)
	{
		float rgb[3];
		HotPipePolicy::Colour(e.heat, shimmer, rgb);
		for (unsigned i = 0; i < 2; i++) {
			NiMaterialProperty* material = Material(Shell(root, i));
			if (!material) continue;
			found = true;
			material->emissiveRGB.r = rgb[0];
			material->emissiveRGB.g = rgb[1];
			material->emissiveRGB.b = rgb[2];
			material->emitMult = 1.0f + rgb[0];
			material->m_uiRevID++;
		}
		e.lastRed = rgb[0];
	}

	static void Tick(Entry& e, NiAVObject* root, float dt)
	{
		if (!HotPipePolicy::Ticking(e.heat, e.running)) {
			e.tick = 0;
			return;
		}
		e.tick -= dt;
		if (e.tick > 0) return;
		e.tick = HotPipePolicy::TickInterval(e.heat, (rand() % 1000) * 0.001f);
		NiGeometry* shell = Shell(root, 0);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!shell || !player) return;
		const NiVector3& at = shell->m_transformWorld.translate;
		float dx = at.x - player->position.x, dy = at.y - player->position.y, dz = at.z - player->position.z;
		if (dx * dx + dy * dy + dz * dz > kTickRange * kTickRange) return;
		PlayRandomFromFolder(kTickFolder, HotPipePolicy::TickVolume(e.heat), &at);
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.25f) return;
		s_clock += dt;
		if (s_clock > 3600) s_clock -= 3600;
		float shimmer = HotPipePolicy::kShimmer * std::sin(s_clock * HotPipePolicy::kShimmerRate);
		for (auto& e : s_entries) {
			if (!e.refID) continue;
			TESObjectREFR* ref = Resolve(e.refID);
			NiAVObject* root = ref ? (NiAVObject*)GetVehicleNode(ref) : nullptr;
			if (!root) {
				e = Entry();
				continue;
			}
			if (!e.ridden) {
				e.running = false;
				e.heat = HotPipePolicy::Step(e.heat, 0, 0, 0, dt);
			}
			bool found = false;
			if (e.heat > 0.001f || e.lastRed > 0) Light(e, root, shimmer, found);
			if (e.heat > 0.001f && !found && !e.logged) {
				e.logged = true;
				Log("hot pipe: %08X has no %s shell", e.refID, kShells[0]);
			}
			Tick(e, root, dt);
			e.logClock += dt;
			if (e.heat > 0.05f && e.logClock >= kLogPeriod) {
				e.logClock = 0;
				Log("hot pipe: %08X heat %.2f red %.2f %s", e.refID, e.heat, e.lastRed,
					e.ridden ? (e.running ? "running" : "ridden, engine off") : "parked");
			}
			bool spent = e.heat <= 0.001f && e.lastRed <= 0 && !e.ridden;
			e.ridden = false;
			if (spent) e = Entry();
		}
	}

	void Reset()
	{
		for (auto& e : s_entries) e = Entry();
	}
}
