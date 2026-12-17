#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameTasks.h"
#include "HorseHoofContact.h"
#include "UserSettings.h"
#include "HorseTravel.h"
#include "HorseCoat.h"
#include "HorseHoofPolicy.h"
#include "HorseHoofEffort.h"
#include "HorseHoofProfiles.h"
#include "HorseHoofSurface.h"
#include "audio/HorseHoofAudio.h"
#include "HorseHoofTraceContact.h"
#include "HorseMotion.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "HavokBodyApi.h"
#include "MaterialApi.h"
#include "SessionLimits.h"
#include "TempParticle.h"
#include "Log.h"
#include <cfloat>
#include <cmath>
#include <cstring>
#include <cstdint>

namespace Drivables {
	void PlayRandomFromFolder(const char* folder, float vol, const NiVector3* at);
}

namespace HorseHoofContact
{
	using namespace Drivables;
	using namespace HorseHoofPolicy;
	using namespace HorseHoofTraceContact;
	constexpr unsigned kSlots = kMaxAiSessions + 1;
	constexpr unsigned kRayBudget = 12, kEffectBudget = 8;
	constexpr float kEffectsPerSecond = 48;
	constexpr unsigned kProfiles = sizeof(HorseHoofProfiles::kProfiles) / sizeof(Profile);
	constexpr const char* kEffectPaths[] = {
		"drivables\\effects\\horse_hoof_dust.nif", "drivables\\effects\\horse_hoof_snow.nif",
		"drivables\\effects\\horse_hoof_water.nif",
		"drivables\\effects\\horse_hoof_dust_fast.nif", "drivables\\effects\\horse_hoof_snow_fast.nif",
		"drivables\\effects\\horse_hoof_water_fast.nif",
		"drivables\\effects\\horse_hoof_dust_scuff.nif", "drivables\\effects\\horse_hoof_snow_scuff.nif",
		"drivables\\effects\\horse_hoof_water_scuff.nif"
	};
	constexpr unsigned kAssets = sizeof(kEffectPaths) / sizeof(kEffectPaths[0]);
	static_assert(kAssets == HorseHoofSurface::kCount * HorseHoofEffort::kVariantCount, "hoof variants by surface");
	struct Sample
	{
		unsigned frame = 0, profile[3] = {}, anchors = 0;
		std::uintptr_t root = 0, sequence = 0, cell = 0;
		float time[3] = {}, weight[3] = {}, frequency = 0, dt = 0;
		NiVector3 origin, sole[4];
		HorseHoofEffort::Output motion;
		bool hardStop = false;
	};
	struct State
	{
		unsigned horse = 0, rider = 0, inputFrame = 0;
		Sample pending, previous;
		Foot feet[4];
		HorseHoofEffort::State effort;
		HorseHoofEffort::Output motion;
		std::uintptr_t motionRoot = 0, motionCell = 0;
		float density = 0;
		bool scuffed[4] = {};
		bool hardStop = false;
		bool testedPlant[2] = {};
		float wet[4] = {};
	};
	static State s_states[kSlots];
	static Surface s_surfaces[kSlots];
	static uint32_t s_surfaceSerial = 0;
	static unsigned s_epochs[kSlots], s_frame, s_rays, s_effects;
	static float s_dt, s_tokens = kEffectBudget;
	static bool s_playing, s_busy, s_attempted[kAssets], s_ready[kAssets];
	struct Operation { Operation() { s_busy = true; } ~Operation() { s_busy = false; } };

	static NiFixedString* Names()
	{
		static NiFixedString names[] = {
			NiFixedString::Intern("Bip01 L Finger0"), NiFixedString::Intern("Bip01 R Finger0"),
			NiFixedString::Intern("Bip01 L Toe0"), NiFixedString::Intern("Bip01 R Toe0")
		};
		return names;
	}
	static bool Finite(const NiVector3& p)
	{
		return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
	}
	static float DistanceSquared(const NiVector3& a, const NiVector3& b)
	{
		float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
		return x*x + y*y + z*z;
	}
	static AnimData* Animation(Actor* horse)
	{
		return horse && horse->baseProcess ? horse->baseProcess->GetAnimData() : nullptr;
	}
	static bool Ready(const NiControllerSequence* seq, const AnimData* data)
	{
		return seq && seq->manager == data->controllerMngr && seq->state == NiControllerSequence::kState_Animating
			&& seq->destFrame == -FLT_MAX && std::isfinite(seq->lastScaledTime)
			&& std::isfinite(seq->frequency) && seq->frequency > 0;
	}
	static int Named(const char* name)
	{
		for (unsigned i = 0; i < kProfiles; ++i)
			if (!std::strcmp(name, HorseHoofProfiles::kProfiles[i].name)) return i;
		return -1;
	}
	static int ProfileFor(const NiControllerSequence* seq, const AnimData* data, bool action)
	{
		const char* key = seq->sequenceName;
		if (action && (!key || !_stricmp(key, "SpecialIdle"))) {
			const auto* idle = data->idleAnim;
			key = idle && idle->idleForm ? idle->idleForm->anim.nifPath.m_data : nullptr;
		}
		if (!key) return -1;
		//bound bs sequences publish a path, while unbound sources retain the nif name
		const char* slash = std::strrchr(key, '\\');
		if (slash) key = slash + 1;
		slash = std::strrchr(key, '/');
		if (slash) key = slash + 1;
		for (unsigned i = 0; i < kProfiles; ++i) {
			const Profile& p = HorseHoofProfiles::kProfiles[i];
			if (action != !std::strcmp(p.sequence, "SpecialIdle")) continue;
			bool nameMatches = !_stricmp(key, p.file) || (!action && !_stricmp(key, p.sequence));
			if (nameMatches && std::fabs(seq->endKeyTime - p.duration) < .001f && seq->beginKeyTime == 0
				&& (seq->cycleType == NiControllerSequence::kCycle_Loop) == p.loop) return i;
		}
		return -1;
	}
	static bool Pose(unsigned slot, Actor* horse, AnimData* data, Sample& out)
	{
		if (!data || data->actor != horse || !data->nSceneRoot || !data->controllerMngr) return false;
		HorseMotion::PoseClock clock;
		int motion = HorseMotion::PublishedPose(slot, horse, data, clock);
		if (motion < 0) return false;
		if (motion) {
			out.anchors = 3;
			for (unsigned a = 0; a < 3; ++a) {
				out.profile[a] = Named(HorseMotion::GaitName(clock.gait, a));
				out.time[a] = clock.time[a];
				out.weight[a] = clock.weights[a];
			}
			out.sequence = clock.identity;
			out.frequency = clock.frequency;
		}
		else {
			bool action = data->idleAnim && data->idleAnim->agSequence;
			auto* seq = action ? data->idleAnim->agSequence : data->animSequence[AnimData::kSequence_Movement];
			if (!Ready(seq, data)) return false;
			int profile = ProfileFor(seq, data, action);
			if (profile < 0) return false;
			out.profile[0] = profile; out.time[0] = seq->lastScaledTime; out.weight[0] = 1;
			out.sequence = reinterpret_cast<std::uintptr_t>(seq);
			out.frequency = seq->frequency; out.anchors = 1;
		}
		float total = 0;
		for (unsigned a = 0; a < out.anchors; ++a) {
			if (out.profile[a] >= kProfiles || out.time[a] < 0 || !std::isfinite(out.time[a])
				|| out.time[a] > HorseHoofProfiles::kProfiles[out.profile[a]].duration + .001f
				|| !std::isfinite(out.weight[a]) || out.weight[a] < 0) return false;
			total += out.weight[a];
		}
		if (total < .99f || total > 1.01f || !std::isfinite(out.frequency) || out.frequency <= 0) return false;
		out.frame = s_frame; out.dt = s_dt;
		out.root = reinterpret_cast<std::uintptr_t>(data->nSceneRoot);
		out.cell = reinterpret_cast<std::uintptr_t>(horse->parentCell);
		out.origin = horse->position;
		return Finite(out.origin);
	}

	void Clear(unsigned slot)
	{
		if (slot >= kSlots) return;
		HorseHoofAudio::Clear(slot);
		++s_epochs[slot];
		s_states[slot] = {};
		s_surfaces[slot] = {};
	}
	bool ReadSurface(unsigned slot, Surface& out)
	{
		if (slot >= kSlots || !s_surfaces[slot].refID) return false;
		out = s_surfaces[slot];
		return true;
	}
	void Reset(const char* reason)
	{
		for (unsigned slot = 0; slot < kSlots; ++slot) Clear(slot);
		s_playing = false; s_tokens = kEffectBudget;
		HorseHoofTraceContact::End(reason);
	}
	void BeginFrame(float dt, bool playing)
	{
		HorseHoofAudio::Tick(dt);
		if (!++s_frame) ++s_frame;
		s_rays = s_effects = 0;
		s_dt = dt;
		s_playing = playing && std::isfinite(dt) && dt > 0 && dt <= .1f;
		if (!s_playing) {
			for (unsigned slot = 0; slot < kSlots; ++slot) Clear(slot);
			return;
		}
		s_tokens = std::fmin(float(kEffectBudget), s_tokens + dt * kEffectsPerSecond);
		for (auto& surface : s_surfaces) surface.age += dt;
	}
	void Capture(unsigned slot, TESObjectREFR* ref)
	{
		if (s_busy || !s_playing || slot >= kSlots || !ref || !ref->IsActor()) return;
		State& state = s_states[slot];
		if (state.inputFrame != s_frame || state.horse != ref->refID || state.pending.frame == s_frame) return;
		Operation operation;
		Actor* horse = (Actor*)ref;
		AnimData* data = Animation(horse);
		Sample sample;
		if (!Pose(slot, horse, data, sample)) { state.pending = {}; state.previous = {}; return; }
		auto token = RideContinuation::Capture(horse, data);
		unsigned epoch = s_epochs[slot];
		TempNiRefObject root(data->nSceneRoot);
		for (unsigned hoof = 0; hoof < 4; ++hoof) {
			NiAVObject* node = data->nSceneRoot->GetObjectByName(&Names()[hoof]);
			if (!node || epoch != s_epochs[slot] || !RideContinuation::Current(token)
				|| reinterpret_cast<std::uintptr_t>(data->nSceneRoot) != sample.root) return;
			const NiTransform& world = node->m_transformWorld;
			const auto& p = HorseHoofProfiles::kSoles[hoof];
			NiVector3 local { p[0] * world.scale, p[1] * world.scale, p[2] * world.scale };
			sample.sole[hoof].SetPS(world.rotate.MultiplyVector(local.PS()));
			sample.sole[hoof].x += world.translate.x;
			sample.sole[hoof].y += world.translate.y;
			sample.sole[hoof].z += world.translate.z;
			if (!Finite(sample.sole[hoof]) || DistanceSquared(sample.sole[hoof], sample.origin) > 300*300) return;
		}
		sample.motion = state.motion;
		sample.hardStop = state.hardStop;
		state.pending = sample;
	}

	static void Windows(const Sample& sample, unsigned hoof, float& lift, float& plant)
	{
		lift = plant = 0;
		for (unsigned a = 0; a < sample.anchors; ++a) {
			const Profile& profile = HorseHoofProfiles::kProfiles[sample.profile[a]];
			float phase = sample.time[a] / profile.duration;
			const Window& w = profile.feet[hoof];
			lift += sample.weight[a] * Within(phase, w.liftStart, w.liftEnd);
			plant += sample.weight[a] * Within(phase, w.plantStart, w.plantEnd);
		}
	}
	static TempParticle::Matrix Rotation(NiVector3 normal, NiVector3 travel)
	{
		float length = std::sqrt(normal.x*normal.x + normal.y*normal.y + normal.z*normal.z);
		normal.x /= length; normal.y /= length; normal.z /= length;
		float dot = travel.x*normal.x + travel.y*normal.y + travel.z*normal.z;
		travel.x -= dot*normal.x; travel.y -= dot*normal.y; travel.z -= dot*normal.z;
		float along = std::sqrt(travel.x*travel.x + travel.y*travel.y + travel.z*travel.z);
		if (along > .001f) {
			travel.x /= along; travel.y /= along; travel.z /= along;
			return {{{travel.x, normal.y*travel.z-normal.z*travel.y, normal.x},
				{travel.y, normal.z*travel.x-normal.x*travel.z, normal.y},
				{travel.z, normal.x*travel.y-normal.y*travel.x, normal.z}}};
		}
		float side = std::hypot(normal.z, normal.x);
		float x = normal.z / side, z = -normal.x / side;
		return {{{x, normal.y*z, normal.x}, {0, normal.z*x-normal.x*z, normal.y}, {z, -normal.y*x, normal.z}}};
	}


	//false cancels the whole observation after a native callback changed its owners
	template<class Current>
	static bool Contact(Actor* horse, Actor* rider, Foot& foot, Row& row, const Current& current, Surface& surface,
		float& wet, const Wetting& wetting, NiVector3 travel = {})
	{
		row.result = kBudget;
		if (s_rays >= kRayBudget) { foot.Consume(); return true; }
		++s_rays;
		GroundProbePolicy policy; policy.above = policy.below = 12; policy.ignoreWater = true;
		NiVector3 sole { row.x, row.y, row.z }, normal;
		float height = 0; int material = -1; bool known = false;
		UInt32 landTexture = 0;
		UInt32 filter = VehicleFilterInfo(horse, LAYER_CAMERAPICK);
		if (!current()) return false;
		bool hit = SceneQueries::ProbeGroundSelected({ nullptr, s_frame, nullptr },
			{ sole, filter, horse, rider, &policy },
			{ &height, &material, nullptr, nullptr, nullptr, &normal, nullptr, &known, &landTexture });
		if (!current()) return false;
		row.material = material;
		row.landTexture = landTexture;
		row.result = kGroundMiss;
		if (!hit) return true;
		row.gap = sole.z - height; row.nx = normal.x; row.ny = normal.y; row.nz = normal.z;
		row.result = kTooFar;
		if (!std::isfinite(row.gap) || std::fabs(row.gap) > 10) return true;
		row.result = kSteep;
		float length = std::sqrt(normal.x*normal.x + normal.y*normal.y + normal.z*normal.z);
		if (!Finite(normal) || length <= .001f || normal.z / length < .65f) return true;
		surface = {horse->refID, HorseTravel::CurrentGeneration(), ++s_surfaceSerial, landTexture,
			reinterpret_cast<uintptr_t>(horse->parentCell), 0, sole.x, sole.y, height,
			normal.x, normal.y, normal.z, material, known};
		foot.Consume();
		if (known) row.surface = MaterialSurfaceType(material);
		if (!current()) return false;
		float water;
		bool hasWater = SceneQueries::ProbeWaterHeight(sole, horse->parentCell, water);
		if (!current()) return false;
		surface.water = hasWater && water > height + .5f;
		HorseCoat::Support(horse->refID, known && !HorseHoofSurface::Snow(landTexture)
			&& (material == kHavokDirt || material == kHavokSand), height, hasWater ? water : -FLT_MAX);
		HorseHoofSurface::Effect effect = HorseHoofSurface::kDust;
		row.effectZ = height + .7f;
		if (hasWater) row.waterDepth = water - height;
		//a hoof leaves the water carrying some and drips it out over a few seconds
		float carried = 0;
		bool wading = false;
		if (hasWater && water > height + .5f) {
			row.result = kWater;
			if (sole.z > water + 10) return true;
			effect = HorseHoofSurface::kSplash;
			row.effectZ = water + .7f;
			normal = { 0, 0, 1 };
			carried = wet = 1;
			wading = true;
		} else if (wet > .05f) {
			row.result = kWet;
			effect = HorseHoofSurface::kSplash;
			carried = wet;
		} else {
			row.result = kUnknown;
			if (!known) return true;
			if (HorseHoofSurface::Snow(row.landTexture)) effect = HorseHoofSurface::kSnow;
			else {
				row.result = kHard;
				//jip kMaterialConvert: raw dirt/sand; sound groups also merge glass into sand
				if (material != kHavokDirt && material != kHavokSand) return true;
			}
		}
		if (carried > 0 && wetting.stepGain > 0) {
			NiVector3 at{sole.x, sole.y, row.effectZ};
			Drivables::PlayRandomFromFolder("Data\\Sound\\fx\\drivables\\hap_horse\\water\\step\\",
				wetting.stepGain * carried * (.5f + .5f * row.effort), &at);
			if (!current()) return false;
		}
		unsigned result = row.result;
		row.result = kBudget;
		if (Drivables::UserSettings::PotatoMode() || s_effects >= kEffectBudget || s_tokens < 1) return true;
		++s_effects; s_tokens -= 1;
		unsigned asset = effect + HorseHoofSurface::kCount * row.variant;
		row.scale = (.8f + .55f * row.effort + (row.variant == HorseHoofEffort::kScuff ? .2f * row.brake : 0))
			* (carried > 0 && !wading ? .5f + .5f * carried : 1);
		bool spawned = s_ready[asset] && TempParticle::Spawn(horse->parentCell, kEffectPaths[asset], Rotation(normal, travel),
			{ sole.x, sole.y, row.effectZ }, .85f, row.scale);
		row.result = !spawned ? kSpawnFailed : result == kWet ? kWet
			: effect == HorseHoofSurface::kSplash             ? kSplash
			: effect == HorseHoofSurface::kSnow               ? kSnow
															  : kDust;
		return current();
	}

	void Update(unsigned slot, Actor* horse, Actor* rider, bool eligible, float speed, Wetting wetting, bool hardStop)
	{
		if (s_busy || slot >= kSlots) return;
		Operation operation;
		if (!s_playing || !eligible || !horse || !rider || !horse->parentCell
			|| horse->IsDeleted() || horse->GetDisabled() || horse->GetDead()) { Clear(slot); return; }
		auto* player = PlayerCharacter::GetSingleton();
		if (!player || !Finite(horse->position) || DistanceSquared(horse->position, player->position) > 2400*2400) { Clear(slot); return; }
		State& state = s_states[slot];
		if (state.inputFrame == s_frame && state.horse == horse->refID && state.rider == rider->refID) return;
		if (state.horse != horse->refID || state.rider != rider->refID || state.inputFrame + 1 != s_frame) Clear(slot);
		if (state.inputFrame == s_frame) return;
		HorseHoofAudio::Clear(slot);
		state.horse = horse->refID; state.rider = rider->refID; state.inputFrame = s_frame;
		unsigned epoch = s_epochs[slot], frame = s_frame;
		auto token = RideContinuation::Capture(horse);
		auto riderToken = RideContinuation::Capture(rider);
		AnimData* data = Animation(horse);
		std::uintptr_t root = data ? reinterpret_cast<std::uintptr_t>(data->nSceneRoot) : 0;
		std::uintptr_t cell = reinterpret_cast<std::uintptr_t>(horse->parentCell);
		NiVector3 origin = horse->position;
		auto current = [&]() {
			if (epoch != s_epochs[slot] || frame != s_frame || !RideContinuation::Current(token)
				|| !RideContinuation::Current(riderToken)) return false;
			AnimData* now = Animation(horse);
			return now && reinterpret_cast<std::uintptr_t>(now->nSceneRoot) == root
				&& reinterpret_cast<std::uintptr_t>(horse->parentCell) == cell
				&& DistanceSquared(horse->position, origin) < 1;
		};
		if (!root || !current()) { Clear(slot); return; }
		const unsigned assets = Drivables::UserSettings::PotatoMode() ? 0 : kAssets;
		for (unsigned effect = 0; effect < assets; ++effect) {
			if (s_attempted[effect]) continue;
			s_attempted[effect] = true;
			auto* loader = ModelLoader::GetSingleton();
			s_ready[effect] = loader && loader->LoadModel(kEffectPaths[effect], 0, true, false, false);
			Names();
			Log("hoof contact: asset %s %s", kEffectPaths[effect], s_ready[effect] ? "ready" : "missing; recorder only");
			if (!current()) return;
		}
		if (state.motionRoot != root || state.motionCell != cell) {
			state.effort = {}; state.density = 0;
			for (bool& scuffed : state.scuffed) scuffed = false;
		}
		state.motionRoot = root; state.motionCell = cell;
		state.motion = state.effort.Step(speed, origin.x, origin.y, s_dt);
		state.hardStop = hardStop;
		if (hardStop && (state.motion.x != 0 || state.motion.y != 0))
			state.motion.brake = 1;
		HorseHoofTraceContact::Begin();
		Sample sample = state.pending, before = state.previous;
		state.pending = {};
		Sample owner;
		bool ownerCurrent = Pose(slot, horse, data, owner) && owner.sequence == sample.sequence
			&& owner.anchors == sample.anchors && owner.profile[0] == sample.profile[0];
		if (!ownerCurrent || sample.frame + 1 != frame || !sample.anchors || sample.root != root
			|| sample.cell != reinterpret_cast<std::uintptr_t>(horse->parentCell)
			|| DistanceSquared(sample.origin, horse->position) > 150*150) {
			state.previous = {}; for (Foot& foot : state.feet) foot = {}; return;
		}
		bool continuous = before.frame + 1 == sample.frame && before.root == sample.root
			&& before.sequence == sample.sequence && before.cell == sample.cell
			&& before.anchors == sample.anchors && DistanceSquared(before.origin, sample.origin) <= 150*150;
		for (unsigned a = 0; continuous && a < sample.anchors; ++a) {
			const Profile& p = HorseHoofProfiles::kProfiles[sample.profile[a]];
			continuous = before.profile[a] == sample.profile[a]
				&& ClockAdvance(before.time[a], sample.time[a], p.duration, p.loop, sample.frequency * sample.dt);
		}
		if (!continuous) for (Foot& foot : state.feet) foot = {};
		state.previous = sample;
		Foot feet[4]; for (unsigned h = 0; h < 4; ++h) feet[h] = state.feet[h];
		float density = state.density;
		bool scuffed[4]; for (unsigned h = 0; h < 4; ++h) scuffed[h] = sample.motion.brake > 0 && state.scuffed[h];
		bool testedPlant[2] = {sample.hardStop && state.testedPlant[0], sample.hardStop && state.testedPlant[1]};
		float wet[4];
		for (unsigned h = 0; h < 4; ++h)
			wet[h] = std::fmax(0.f, state.wet[h] - (wetting.seconds > 0 ? sample.dt / wetting.seconds : 1));
		for (unsigned hoof = 0; hoof < 4; ++hoof) {
			Row row;
			row.frame = sample.frame; row.slot = slot; row.horse = state.horse; row.hoof = hoof; row.profile = sample.profile[0];
			row.phase = sample.time[0] / HorseHoofProfiles::kProfiles[row.profile].duration;
			NiVector3 sole = sample.sole[hoof];
			row.x = sole.x; row.y = sole.y; row.z = sole.z;
			Windows(sample, hoof, row.lift, row.plant);
			bool candidate = feet[hoof].Step(row.lift, row.plant, sample.dt, sole.z - sample.origin.z) && continuous;
			if (continuous && sample.hardStop && sample.motion.brake > 0 && hoof >= 2
				&& row.plant >= .6f && !scuffed[hoof] && !testedPlant[hoof - 2]) {
				candidate = true;
				testedPlant[hoof - 2] = true;
			}
			row.result = row.lift >= .6f ? kSwing : kObserving;
			row.speed = sample.motion.speed; row.effort = sample.motion.effort; row.brake = sample.motion.brake;
			if (candidate) {
				density += row.effort;
				row.variant = density >= 1 ? HorseHoofEffort::kFast : HorseHoofEffort::kRegular;
				if (density >= 1) density -= 1;
				if (row.brake > 0 && (!sample.hardStop || hoof >= 2) && !scuffed[hoof]) row.variant = HorseHoofEffort::kScuff;
				if (!Contact(horse, rider, feet[hoof], row, current, s_surfaces[slot], wet[hoof], wetting, {sample.motion.x, sample.motion.y, 0})) return;
				if (row.variant == HorseHoofEffort::kScuff && (row.result == kDust || row.result == kSnow || row.result == kSplash || row.result == kWet)) scuffed[hoof] = true;
			}
			HorseHoofTraceContact::Add(row);
		}
		if (current()) {
			HorseHoofAudio::Publish(slot, horse->refID, HorseTravel::CurrentGeneration(), cell, origin, s_surfaces[slot]);
			state.density = density;
			state.testedPlant[0] = testedPlant[0];
			state.testedPlant[1] = testedPlant[1];
			for (unsigned h = 0; h < 4; ++h) {
				state.feet[h] = feet[h];
				state.scuffed[h] = scuffed[h];
				state.wet[h] = wet[h];
			}
		}
	}
}
