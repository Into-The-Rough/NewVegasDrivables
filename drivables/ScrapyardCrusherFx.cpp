#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameSound.h"
#include "internal/netimmerse.h"
#include "ScrapyardCrusherFx.h"
#include "GlassDamageRuntime.h"
#include "HeadlightRuntime.h"
#include "HeadlightAccess.h"
#include "VehicleGlass.h"
#include "VehicleProfiles.h"
#include "TempParticle.h"
#include "SceneApi.h"
#include "Log.h"
#include "../audio/SoundPlayback.h"
#include <algorithm>
#include <cmath>

namespace Drivables::ScrapyardCrusherFx {
	constexpr unsigned kTyres = 4;
	constexpr float kFlashSeconds = 0.5f;
	constexpr float kSmokeIdle = 0.75f, kSmokeStrained = 0.3f;
	constexpr float kPitchStrained = 18.0f;
	constexpr float kPumpX = 360.0f, kPumpY = -30.0f, kStackX = 392.0f, kStackY = -47.0f, kStackTop = 204.0f;
	constexpr float kBarrelX = 268.0f, kBarrelY = 200.0f, kBarrelTop = 330.0f;
	constexpr const char* kBeacons[2] = {"CrusherBeaconGlowL", "CrusherBeaconGlowR"};
	constexpr const char* kKlaxon = "sound\\fx\\qst\\qst_klaxon_a_lp.wav";
	constexpr const char* kPumpStart = "sound\\fx\\obj\\nelsongenerator\\obj_nelsongenerator_acti.wav";
	constexpr const char* kPumpLoop = "sound\\fx\\obj\\nelsongenerator\\obj_nelsongenerator_lp.wav";
	constexpr const char* kHydraulics = "sound\\fx\\amb\\vault\\hydraulic\\";
	constexpr const char* kSteam = "sound\\fx\\amb\\hoover\\steamburst\\";
	constexpr const char* kTyrePops = "sound\\fx\\drivables\\foley\\tyre_puncture\\";
	constexpr const char* kSmoke = "meshes\\mps\\mpssmokemed01.nif";
	constexpr const char* kSparks = "meshes\\mps\\mpssparksburst01.nif";
	constexpr const char* kDust = "drivables\\effects\\horse_hoof_dust_fast.nif";

	static bool s_running, s_lit, s_loaded, s_smokeReady, s_sparksReady, s_dustReady;
	static float s_flash, s_smoke;
	static Sound s_klaxon, s_pump, s_cue, s_pop;
	static unsigned s_pops;
	static UInt32 s_seed = 0x2F6E2B1;

	static float Random()
	{
		s_seed = s_seed * 1664525 + 1013904223;
		return (float)(s_seed >> 8) / 16777216.0f;
	}

	static NiVector3 World(const Site& site, float x, float y, float z)
	{
		NiVector3 at;
		at.x = site.x + x * site.cosine + y * site.sine;
		at.y = site.y - x * site.sine + y * site.cosine;
		at.z = site.bed + z;
		return at;
	}

	static void LoadEffects()
	{
		if (s_loaded) return;
		s_loaded = true;
		ModelLoader* loader = ModelLoader::GetSingleton();
		if (!loader) return;
		s_smokeReady = loader->LoadModel(kSmoke, 0, true, false, false) != nullptr;
		s_sparksReady = loader->LoadModel(kSparks, 0, true, false, false) != nullptr;
		s_dustReady = loader->LoadModel(kDust, 0, true, false, false) != nullptr;
		Log("crusher fx: smoke %d sparks %d dust %d", s_smokeReady, s_sparksReady, s_dustReady);
	}

	static void Puff(const Site& site, bool ready, const char* path, const NiVector3& at, float lifetime, float scale)
	{
		auto* frame = ready ? site.frame.Get() : nullptr;
		if (!frame || !frame->parentCell) return;
		TempParticle::Matrix up = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
		TempParticle::Spawn(frame->parentCell, path, up, {at.x, at.y, at.z}, lifetime, scale);
	}

	static void Scatter(const Site& site, unsigned dust, unsigned sparks, float head, float scale)
	{
		for (unsigned i = 0; i < dust; ++i)
			Puff(site, s_dustReady, kDust, World(site, (Random() - 0.5f) * 300, (Random() - 0.5f) * 480, 12), 1.2f, scale);
		for (unsigned i = 0; i < sparks; ++i)
			Puff(site, s_sparksReady, kSparks, World(site, (Random() - 0.5f) * 240, (Random() - 0.5f) * 400, head), 0.45f, 1.0f);
	}

	//0x8D1960 = the explosion camera shake, strength and source, it fades with distance
	static void Shake(const Site& site, float strength)
	{
		NiVector3 at = World(site, 0, 0, 0);
		CdeclCall<void>(0x8D1960, strength, &at);
	}

	static void Cue(const char* folder, const NiVector3& at, Sound& handle)
	{
		char path[260];
		if (!SoundPlayback::PickFromFolder(folder, path)) return;
		SoundPlayback::StopLoopHandle(false, handle);
		SoundPlayback::StartCueAt(handle, path, 1.0f, at);
	}

	static void Beacons(TESObjectREFR* frame, bool lit)
	{
		NiNode* root = frame && !frame->GetDisabled() ? frame->GetRefNiNode() : nullptr;
		if (!root) return;
		for (const char* name : kBeacons) {
			NiFixedString key = NiFixedString::Intern(name);
			NiAVObject* glow = root->GetObjectByName(&key);
			if (!glow || ((glow->m_flags & 1) != 0) == !lit) continue;
			glow->SetHidden(!lit);
			//a hidden glow skips the scene update, its transform is stale when revealed
			if (lit) UpdateSceneObject((UInt8*)glow);
		}
	}

	void Warn(const Site& site)
	{
		LoadEffects();
		s_running = true;
		s_flash = s_smoke = 0;
		s_pops = 0;
		NiVector3 pump = World(site, kPumpX, kPumpY, 40);
		SoundPlayback::StopLoopHandle(false, s_klaxon);
		SoundPlayback::StopLoopHandle(false, s_pump);
		SoundPlayback::StopLoopHandle(false, s_cue);
		SoundPlayback::StartLoop3DAt(&s_klaxon, kKlaxon, 0.8f, World(site, 0, -300, 340));
		SoundPlayback::StartCueAt(s_cue, kPumpStart, 1.0f, pump);
		SoundPlayback::StartLoop3DAt(&s_pump, kPumpLoop, 0.9f, pump);
	}

	void Lower(const Site& site)
	{
		SoundPlayback::StopLoopHandle(false, s_klaxon);
		Cue(kHydraulics, World(site, 0, 0, 500), s_cue);
	}

	void Reach(const Site& site, TESObjectREFR* vehicle)
	{
		if (!s_running || !vehicle) return;
		UInt32 id = vehicle->refID;
		VehicleReference car(vehicle);
		s_pops += kTyres;
		Scatter(site, 2, 3, 100, 1.6f);
		Shake(site, 0.25f);
		Log("crusher fx: lid on %08X", id);
		if (!s_running || !car.Get() || vehicle->GetDisabled()) return;
		//the pose is temporary until the car actually leaves the world
		constexpr UInt8 kAllPanes = 0xFF, kBothLamps = 3;
		GlassPane panes[VehicleGlass::kPanelCapacity];
		UInt32 count = GlassPanes(vehicle, panes, VehicleGlass::kPanelCapacity);
		UInt8 lost = VehicleGlassState(id);
		for (UInt32 i = 0; i < count; ++i) {
			if (lost & panes[i].bit) continue;
			ApplyGlassState(vehicle, kAllPanes);
			if (!s_running || !car.Get() || vehicle->GetDisabled()) return;
			if (auto* profile = ProfileForVehicle(vehicle)) PlayVehicleSound(profile->sndGlass, 1.0f);
			break;
		}
		if (!s_running || !car.Get() || vehicle->GetDisabled()) return;
		ApplyLampState(vehicle, kBothLamps);
		if (!s_running || !car.Get() || vehicle->GetDisabled()) return;
		auto* profile = ProfileForVehicle(vehicle);
		if (!profile || !HasHeadlights(*profile)) return;
		UInt8 fitted = Headlamps(*profile) == 1 ? 1 : kBothLamps;
		if ((LampMaskFor(id) & fitted) != fitted) PlayVehicleSound(profile->sndHeadlamp, 1.0f);
	}

	void Crunch(const Site& site, float head)
	{
		if (!s_running) return;
		Scatter(site, 1, 1, head, 1.2f);
		Shake(site, 0.12f);
		if (s_pops) {
			--s_pops;
			Cue(kTyrePops, World(site, 0, 0, 30), s_pop);
		}
	}

	void Bottom(const Site& site, float head)
	{
		if (!s_running) return;
		Scatter(site, 5, 3, head, 2.4f);
		Shake(site, 0.45f);
	}

	void Lift(const Site& site, float head)
	{
		if (!s_running) return;
		Cue(kSteam, World(site, 0, 0, head + 200), s_cue);
		for (float x : {-kBarrelX, kBarrelX})
			for (float y : {-kBarrelY, kBarrelY}) Puff(site, s_smokeReady, kSmoke, World(site, x, y, kBarrelTop), 1.2f, 0.5f);
	}

	void Update(const Site& site, float dt, float strain)
	{
		if (!s_running) return;
		strain = (std::min)((std::max)(strain, 0.0f), 1.0f);
		s_flash = std::fmod(s_flash + dt, kFlashSeconds);
		bool lit = s_flash < kFlashSeconds * 0.5f;
		if (lit != s_lit) Beacons(site.frame.Get(), s_lit = lit);
		SoundPlayback::SetLoopPitchPct(s_pump, kPitchStrained * strain);
		if ((s_smoke -= dt) > 0) return;
		s_smoke = kSmokeIdle + (kSmokeStrained - kSmokeIdle) * strain;
		Puff(site, s_smokeReady, kSmoke, World(site, kStackX, kStackY, kStackTop), 1.65f, 0.45f + 0.5f * strain);
	}

	void Stop(TESObjectREFR* frame)
	{
		SoundPlayback::StopLoopHandle(false, s_klaxon);
		SoundPlayback::StopLoopHandle(false, s_pump);
		SoundPlayback::StopLoopHandle(false, s_cue);
		SoundPlayback::StopLoopHandle(false, s_pop);
		if (s_lit) Beacons(frame, false);
		s_running = s_lit = false;
		s_pops = 0;
	}
}
