#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "HorseCoat.h"
#include "HorseCoatPolicy.h"
#include "HorseCoatWeather.h"
#include "HorseCoatMaterial.h"
#include "HorseCoatCache.h"
#include "HorseAppearance.h"
#include "HorseTackPolicy.h"
#include "HorseHoofSurface.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "HavokBodyApi.h"
#include "MaterialApi.h"
#include "RideApi.h"
#include "Log.h"
#include <map>
#include <cfloat>
#include <cstdio>

namespace Drivables { bool ActorInWater(Actor* actor); }

namespace Drivables::HorseCoat
{
	using HorseCoatPolicy::State;
	using HorseCoatWeather::Exposure;
	constexpr unsigned kSlots = 64;
	constexpr double kBrushLifetime = 60;
	struct Brush
	{
		BrushToken token = 0;
		unsigned id = 0, cellID = 0, epoch = 0;
		std::uintptr_t actor = 0, root = 0, cell = 0;
		double expires = 0;
	};
	struct Slot
	{
		unsigned id = 0, cell = 0;
		std::uintptr_t actor = 0, root = 0, cellPointer = 0, world = 0;
		unsigned cellStage = 0;
		bool interior = false;
		float x = 0, y = 0, z = 0, supportX = 0, supportY = 0, ground = 0, water = -FLT_MAX;
		double time = 0, retry = 0, logged = 0, supportTime = -1;
		double exertionTime = -1, coverTime = -1, rainSince = 0;
		float effort = 0, effortTime = 0, coverX = 0, coverY = 0, coverZ = 0;
		Exposure cover = Exposure::Unknown;
		bool seeded = false, dusty = false;
	};
	static Slot s_slots[kSlots];
	static std::map<unsigned, State> s_states, s_beforeLoad;
	static HorseTackPolicy::LoadState s_load;
	static unsigned s_cursor = 0, s_coverCursor = 0, s_epoch = 1, s_weatherRevision = 0;
	static double s_clock = 0;
	static float s_tick = 0;
	static bool s_busy = false, s_enabled = true, s_playing = false, s_raining = false;
	static Brush s_brush;
	static BrushToken s_brushSerial = 0;
	struct Operation
	{
		bool previous = s_busy;
		Operation() { s_busy = true; }
		~Operation() { s_busy = previous; }
	};
	static void InvalidateBrush()
	{
		s_brush = {};
		++s_epoch;
	}

	static Actor* Resolve(unsigned id)
	{
		unsigned epoch = s_epoch;
		auto* form = id ? LookupForm(id) : nullptr;
		auto unchanged = [&]() { return epoch == s_epoch && LookupForm(id) == form && epoch == s_epoch; };
		if (!form || !unchanged() || !form->GetIsReference() || !unchanged()) return nullptr;
		if (!form->IsActor() || !unchanged()) return nullptr;
		auto* horse = static_cast<Actor*>(form);
		bool disabled = horse->GetDisabled();
		if (!unchanged()) return nullptr;
		return !horse->IsDeleted() && !disabled && horse->baseForm
			&& HorseAppearance::IsBase(horse->baseForm->refID) ? horse : nullptr;
	}
	static Slot* Find(unsigned id)
	{
		for (auto& slot : s_slots) if (id && slot.id == id) return &slot;
		return nullptr;
	}
	static void Rebase()
	{
		s_playing = false;
		for (auto& slot : s_slots) {
			slot.seeded = false; slot.supportTime = slot.coverTime = slot.exertionTime = -1;
			slot.effort = slot.effortTime = 0; slot.cover = Exposure::Unknown;
		}
	}
	static void CellScene(Slot& slot, TESObjectCELL* cell)
	{
		slot.cell = cell->refID; slot.cellPointer = reinterpret_cast<std::uintptr_t>(cell);
		slot.world = reinterpret_cast<std::uintptr_t>(cell->worldSpace);
		slot.interior = cell->IsInterior(); slot.cellStage = cell->loadingStage;
	}
	static bool CellCurrent(const Slot& slot, TESObjectCELL* cell)
	{
		return cell && cell->refID == slot.cell && reinterpret_cast<std::uintptr_t>(cell) == slot.cellPointer
			&& reinterpret_cast<std::uintptr_t>(cell->worldSpace) == slot.world
			&& cell->IsInterior() == slot.interior && cell->loadingStage == slot.cellStage;
	}
	static bool Current(const Slot& slot, unsigned epoch)
	{
		if (epoch != s_epoch) return false;
		auto* horse = Resolve(slot.id);
		return horse && reinterpret_cast<std::uintptr_t>(horse) == slot.actor
			&& reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode()) == slot.root
			&& CellCurrent(slot, horse->parentCell)
			&& std::fabs(horse->position.x - slot.x) < 1 && std::fabs(horse->position.y - slot.y) < 1
			&& std::fabs(horse->position.z - slot.z) < 1 && epoch == s_epoch;
	}
	static State Read(unsigned id)
	{
		auto found = s_states.find(id);
		return found == s_states.end() ? State{} : found->second;
	}
	static void Write(unsigned id, const State& state)
	{
		if (!id || !HorseCoatPolicy::Valid(state)) return;
		if (!state.dirt && !state.wet[0] && !state.wet[1] && !state.wet[2] && !state.sweat) {
			s_states.erase(id);
			return;
		}
		auto found = s_states.find(id);
		if (found != s_states.end()) found->second = state;
		else if (s_states.size() < HorseCoatPolicy::kMaxSaved) s_states.emplace(id, state);
	}
	static bool BrushCurrent(const Brush& brush)
	{
		if (!s_enabled || brush.epoch != s_epoch || s_clock >= brush.expires) return false;
		auto* horse = Resolve(brush.id);
		return horse && !horse->GetDead() && reinterpret_cast<std::uintptr_t>(horse) == brush.actor
			&& reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode()) == brush.root
			&& reinterpret_cast<std::uintptr_t>(horse->parentCell) == brush.cell
			&& horse->parentCell && horse->parentCell->refID == brush.cellID && brush.epoch == s_epoch;
	}
	float Dirt(unsigned id)
	{
		return s_enabled ? Read(id).dirt : 0;
	}
	View Inspect(unsigned id, TESObjectREFR* current)
	{
		State state = Read(id);
		const Slot* slot = Find(id);
		bool sampled = slot && current && reinterpret_cast<std::uintptr_t>(current) == slot->actor
			&& reinterpret_cast<std::uintptr_t>(current->GetRefNiNode()) == slot->root
			&& slot->root && CellCurrent(*slot, current->parentCell);
		return { s_enabled, sampled,
			state.dirt, (std::max)({ state.wet[0], state.wet[1], state.wet[2] }), state.sweat };
	}
	BrushToken BeginBrush(unsigned id)
	{
		if (s_busy || !s_enabled) return 0;
		Operation operation;
		if (s_brush.token && s_clock >= s_brush.expires) s_brush = {};
		if (s_brush.token || Dirt(id) < HorseCoatPolicy::kBrushMinimum || s_brushSerial == UINT64_MAX) return 0;
		Brush brush;
		brush.epoch = s_epoch;
		auto* horse = Resolve(id);
		if (!horse || horse->GetDead() || !horse->parentCell || !horse->GetRefNiNode()) return 0;
		brush.id = id;
		brush.actor = reinterpret_cast<std::uintptr_t>(horse);
		brush.root = reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode());
		brush.cell = reinterpret_cast<std::uintptr_t>(horse->parentCell);
		brush.cellID = horse->parentCell->refID;
		brush.expires = s_clock + kBrushLifetime;
		int coat = HorseCoatMaterial::Coat(id);
		if (coat < 0 || !BrushCurrent(brush) || Dirt(id) < HorseCoatPolicy::kBrushMinimum) return 0;
		brush.token = ++s_brushSerial;
		s_brush = brush;
		return brush.token;
	}

	void Observe(unsigned id)
	{
		if (!id || Find(id)) return;
		for (auto& slot : s_slots) if (!slot.id) { slot.id = id; return; }
	}
	void Exertion(unsigned id, float effort, float dt)
	{
		if (s_busy || !s_enabled || !s_playing) return;
		Slot* slot = Find(id);
		if (!slot || !slot->seeded) return;
		if (!std::isfinite(effort) || effort <= 0 || effort > 1
			|| !std::isfinite(dt) || dt <= 0 || dt > .25f) {
			slot->effort = slot->effortTime = 0; slot->exertionTime = -1;
			return;
		}
		if (s_clock - slot->exertionTime > .5 || s_clock - slot->time > 2)
			slot->effort = slot->effortTime = 0;
		float accepted = (std::min)(dt, 2 - slot->effortTime);
		slot->effort += effort * accepted; slot->effortTime += accepted;
		slot->exertionTime = s_clock;
	}
	void Support(unsigned id, bool dusty, float ground, float water)
	{
		if (s_busy) return;
		unsigned epoch = s_epoch;
		Slot* slot = Find(id);
		if (!slot || !slot->seeded || !std::isfinite(ground)) return;
		auto* horse = Resolve(id);
		if (!horse || reinterpret_cast<std::uintptr_t>(horse) != slot->actor
			|| reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode()) != slot->root
			|| !CellCurrent(*slot, horse->parentCell) || epoch != s_epoch) return;
		slot->supportTime = s_clock;
		slot->supportX = horse->position.x; slot->supportY = horse->position.y;
		slot->ground = ground; slot->water = water; slot->dusty = dusty;
	}
	static HorseCoatCache::Status RuntimePaths(int coat, const HorseCoatPolicy::Look& look,
		char (&diffuse)[MAX_PATH], char (&normal)[MAX_PATH], const char*& normalPath)
	{
		using HorseCoatCache::Status;
		HorseCoatBuildPolicy::State state{static_cast<std::uint32_t>(coat), look.dirt, look.extent, look.intensity,
			HorseCoatBuildPolicy::Sweats(coat) ? look.sweat : 0};
		if (!HorseCoatBuildPolicy::Valid(state)) return Status::Failed;
		Status made = Status::Ready, gloss = Status::Ready;
		if (HorseCoatBuildPolicy::DiffuseBuilt(state)) made = HorseCoatCache::Diffuse(state, diffuse, MAX_PATH);
		else strcpy_s(diffuse, HorseCoatBuildPolicy::kFullWetFile);
		if (HorseCoatBuildPolicy::NormalBuilt(state)) {
			gloss = HorseCoatCache::Normal(state, normal, MAX_PATH);
			normalPath = normal;
		}
		if (made == Status::Failed || gloss == Status::Failed) return Status::Failed;
		return made == Status::Pending || gloss == Status::Pending ? Status::Pending : Status::Ready;
	}
	static bool Render(unsigned id, const State& state)
	{
		auto look = HorseCoatPolicy::Appearance(state);
		if (!look.dirt && !look.extent && !look.sweat) { HorseCoatMaterial::Clear(id); return true; }
		unsigned epoch = s_epoch;
		auto* horse = Resolve(id);
		if (!horse || !horse->parentCell) return false;
		Slot scene; scene.id = id;
		scene.actor = reinterpret_cast<std::uintptr_t>(horse);
		scene.root = reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode());
		CellScene(scene, horse->parentCell);
		scene.x = horse->position.x; scene.y = horse->position.y; scene.z = horse->position.z;
		int coat = HorseCoatMaterial::Coat(id);
		if (!Current(scene, epoch)) return false;
		if (coat < 0) {
			HorseCoatMaterial::Clear(id);
			return false;
		}
		char diffuse[MAX_PATH], normal[MAX_PATH];
		const char* normalPath = nullptr;
		auto status = RuntimePaths(coat, look, diffuse, normal, normalPath);
		//a pending build keeps the applied look until its file exists
		if (status == HorseCoatCache::Status::Pending) return true;
		if (status == HorseCoatCache::Status::Failed) return false;
		return HorseCoatMaterial::Apply(id, diffuse, normalPath, look.sheen);
	}
	float CompleteBrush(BrushToken token, bool completed)
	{
		if (!token || token != s_brush.token) return 0;
		Brush brush = s_brush;
		//consume before material callbacks can reenter completion or start another brush
		s_brush = {};
		if (s_busy || !completed) return 0;
		Operation operation;
		if (!BrushCurrent(brush)) return 0;
		State before = Read(brush.id), after = before;
		float removed = (std::min)(before.dirt, HorseCoatPolicy::kBrushAmount);
		if (!HorseCoatPolicy::Valid(before) || removed <= 0) return 0;
		int coat = HorseCoatMaterial::Coat(brush.id);
		if (coat < 0 || !BrushCurrent(brush)) return 0;
		after.dirt -= removed;
		if (!Render(brush.id, after) || !BrushCurrent(brush)) return 0;
		int currentCoat = HorseCoatMaterial::Coat(brush.id);
		if (currentCoat != coat || !BrushCurrent(brush)) return 0;
		auto look = HorseCoatPolicy::Appearance(after);
		if (!look.dirt && !look.extent && !look.sweat) {
			bool installed = HorseCoatMaterial::Current(brush.id);
			if (installed || !BrushCurrent(brush)) return 0;
		}
		State current = Read(brush.id);
		if (current.dirt != before.dirt || current.sweat != before.sweat) return 0;
		for (unsigned i = 0; i < 3; ++i) if (current.wet[i] != before.wet[i]) return 0;
		Write(brush.id, after);
		Log("horse coat: brushed ref=%08X removed=%.1f%% dirt=%.1f%% wet=%.2f/%.2f/%.2f sweat=%.1f%%",
			brush.id, removed * 100, after.dirt * 100, after.wet[0], after.wet[1], after.wet[2], after.sweat * 100);
		return removed;
	}
	static bool CoverValid(const Slot& slot)
	{
		return slot.coverTime >= 0 && s_clock - slot.coverTime < 8
			&& std::hypot(std::hypot(slot.x - slot.coverX, slot.y - slot.coverY), slot.z - slot.coverZ) <= 32;
	}
	static void RefreshCover(unsigned epoch)
	{
		for (unsigned i = 0, probes = 0; i < kSlots && probes < 2; ++i) {
			Slot before = s_slots[s_coverCursor], scene = before;
			s_coverCursor = (s_coverCursor + 1) % kSlots;
			if (!before.id || !before.seeded) continue;
			auto* horse = Resolve(before.id);
			if (epoch != s_epoch || !s_playing) return;
			if (!horse || horse->GetDead() || !horse->parentCell
				|| reinterpret_cast<std::uintptr_t>(horse) != before.actor
				|| reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode()) != before.root
				|| !CellCurrent(before, horse->parentCell)) continue;
			scene.x = horse->position.x; scene.y = horse->position.y; scene.z = horse->position.z;
			if (!std::isfinite(scene.x) || !std::isfinite(scene.y) || !std::isfinite(scene.z) || CoverValid(scene)) continue;
			float scale = horse->GetScale();
			if (!Current(scene, epoch) || !s_playing) return;
			if (!std::isfinite(scale) || scale < .1f || scale > 10) continue;
			++probes;
			Exposure cover = HorseCoatWeather::Probe(before.id, scale);
			if (!Current(scene, epoch) || !s_playing) return;
			Slot* slot = Find(before.id);
			if (!slot) continue;
			double gap = s_clock - before.coverTime;
			//nearby open endpoints approximate only the last quarter-second of travel
			bool bridge = cover == Exposure::Open && before.cover == Exposure::Open
				&& before.coverTime >= 0 && gap > 0 && gap <= .5
				&& std::hypot(scene.x - before.coverX, scene.y - before.coverY) <= 1600 * gap + 8
				&& std::fabs(scene.z - before.coverZ) <= 800 * gap + 8;
			slot->cover = cover; slot->coverTime = s_clock;
			slot->coverX = scene.x; slot->coverY = scene.y; slot->coverZ = scene.z;
			slot->rainSince = bridge ? (std::max)(before.coverTime, s_clock - .25) : s_clock;
		}
	}
	static void Sample(unsigned id)
	{
		Slot* found = Find(id);
		if (!found) return;
		Slot before = *found, next = before;
		found->effort = found->effortTime = next.effort = next.effortTime = 0;
		found->exertionTime = next.exertionTime = -1;
		unsigned epoch = s_epoch;
		auto* horse = Resolve(id);
		if (epoch != s_epoch || !s_playing) return;
		auto* root = horse ? horse->GetRefNiNode() : nullptr;
		if (!horse || !root || !horse->parentCell || horse->GetDead()) {
			if (s_brush.id == id) s_brush = {};
			*found = {};
			HorseCoatMaterial::Clear(id);
			return;
		}
		next.actor = reinterpret_cast<std::uintptr_t>(horse);
		next.root = reinterpret_cast<std::uintptr_t>(root); CellScene(next, horse->parentCell);
		if (s_brush.id == id && (s_brush.actor != next.actor || s_brush.root != next.root
			|| s_brush.cell != reinterpret_cast<std::uintptr_t>(horse->parentCell) || s_brush.cellID != next.cell))
			s_brush = {};
		next.x = horse->position.x; next.y = horse->position.y; next.z = horse->position.z;
		if (!std::isfinite(next.x) || !std::isfinite(next.y) || !std::isfinite(next.z)) return;
		float dt = s_clock - before.time;
		bool sameScene = before.actor == next.actor && before.root == next.root && before.cell == next.cell
			&& before.cellPointer == next.cellPointer && before.world == next.world
			&& before.interior == next.interior && before.cellStage == next.cellStage;
		bool same = before.seeded && sameScene;
		if (!sameScene) {
			next.supportTime = next.coverTime = -1; next.cover = Exposure::Unknown; next.retry = 0;
			HorseCoatMaterial::Clear(id);
			if (!Current(next, epoch) || !s_playing) return;
		}
		float scale = horse->GetScale();
		if (!Current(next, epoch) || !s_playing || !std::isfinite(scale) || scale < .1f || scale > 10) return;
		float distance = same ? std::hypot(next.x - before.x, next.y - before.y) : 0;
		bool continuous = same && dt > 0 && dt <= 2 && distance <= 1600 * dt + 8
			&& std::fabs(next.z - before.z) <= 800 * dt + 8;
		bool support = same && next.supportTime >= 0 && s_clock - next.supportTime < .35f
			&& std::hypot(next.x - next.supportX, next.y - next.supportY) < 24 * scale
			&& std::fabs(next.z - next.ground) <= 18 * scale;
		float ground = next.ground, water = next.water;
		bool dusty = next.dusty;
		if (!support) {
			GroundProbePolicy policy; policy.above = 12 * scale; policy.below = 24 * scale; policy.ignoreWater = true;
			NiVector3 position { next.x, next.y, next.z }, normal;
			int material = -1; bool known = false; UInt32 land = 0;
			UInt32 filter = VehicleFilterInfo(horse, LAYER_CAMERAPICK);
			if (!Current(next, epoch) || !s_playing) return;
			support = SceneQueries::ProbeGroundSelected({ nullptr, 0, nullptr },
				{ position, filter, horse, PlayerCharacter::GetSingleton(), &policy },
				{ &ground, &material, nullptr, nullptr, nullptr, &normal, nullptr, &known, &land });
			if (!Current(next, epoch) || !s_playing) return;
			support = support && std::isfinite(ground) && std::fabs(next.z - ground) <= 18 * scale
				&& std::isfinite(normal.z) && normal.z > .65f;
			dusty = support && known && (material == kHavokDirt || material == kHavokSand) && !HorseHoofSurface::Snow(land);
			water = -FLT_MAX;
			SceneQueries::ProbeWaterHeight(position, horse->parentCell, water);
			if (!Current(next, epoch) || !s_playing) return;
		}
		//mountswimming clears the animation flag; use its controller query below unsupported feet
		bool immersed = support ? water > ground + scale : horse->inWater && ActorInWater(horse);
		if (!Current(next, epoch) || !s_playing) return;
		unsigned extent = immersed ? HorseCoatPolicy::Extent((water - next.z) / scale) : 0;
		State state = Read(id);
		if (same && dt > 0 && dt <= 30)
			HorseCoatPolicy::Step(state, dt, continuous ? distance : 0, continuous && support && dusty, extent,
				continuous && s_raining && CoverValid(next) && next.cover == Exposure::Open
					? static_cast<float>((std::max)(0.0, s_clock - (std::max)(before.time, next.rainSince))) : 0);
		if (continuous) {
			float effort = support && distance >= 30 * scale * dt && before.exertionTime >= 0
				&& s_clock - before.exertionTime <= .5 && before.effortTime > 0
				? before.effort * (std::min)(1.0f, dt / before.effortTime) : 0;
			if (effort > 0 && !HorseCoatBuildPolicy::Sweats(HorseCoatMaterial::Coat(id))) effort = 0;
			if (!Current(next, epoch) || !s_playing) return;
			HorseCoatPolicy::Sweat(state, dt, effort);
		}
		Write(id, state);
		next.time = s_clock; next.seeded = true;
		if (s_clock >= next.retry) {
			bool applied = Render(id, state);
			if (!Current(next, epoch) || !s_playing) return;
			if (!applied) {
				next.retry = s_clock + 30;
				Log("horse coat: appearance deferred ref=%08X root=%08X; unsupported or replaced material/asset", id, (UInt32)next.root);
			}
		}
		auto look = HorseCoatPolicy::Appearance(state);
		if (!same || s_clock - before.logged >= 30) {
			Log("horse coat: state ref=%08X dirt=%.1f%% wet=%.2f/%.2f/%.2f sweat=%.1f%% travel=%.1f support=%u dust=%u depth=%.1f rain=%u cover=%u look=%u/%u/%u/%u",
				id, state.dirt * 100, state.wet[0], state.wet[1], state.wet[2], state.sweat * 100, continuous ? distance : 0,
				support, dusty, immersed ? (water - next.z) / scale : 0, s_raining, static_cast<unsigned>(next.cover),
				look.dirt, look.extent, look.intensity, look.sweat);
			next.logged = s_clock;
		}
		if (Slot* slot = Find(id)) *slot = next;
	}

	void ResetVisuals()
	{
		Operation operation;
		InvalidateBrush();
		for (auto& slot : s_slots) slot = {};
		s_tick = 0; s_cursor = s_coverCursor = 0; s_playing = s_raining = false;
		HorseCoatMaterial::Reset();
	}
	void Update(float dt, bool playing, bool enabled)
	{
		if (s_busy) {
			if (!playing || !std::isfinite(dt) || dt <= 0 || dt > .5f) Rebase();
			if (s_enabled != enabled) {
				s_enabled = enabled;
				InvalidateBrush();
				HorseCoatMaterial::Reset();
				Rebase();
			}
			return;
		}
		Operation operation;
		if (s_enabled != enabled) {
			s_enabled = enabled;
			InvalidateBrush();
			HorseCoatMaterial::Reset();
			Rebase();
		}
		if (!enabled || !playing || !std::isfinite(dt) || dt <= 0 || dt > .5f) {
			Rebase();
			s_tick = 0;
			return;
		}
		s_playing = true;
		s_clock += dt; s_tick += dt;
		if (s_tick < .2f) return;
		s_tick = 0;
		unsigned epoch = s_epoch, ridden = GetPlayerVehicle();
		if (auto* horse = Resolve(ridden)) Observe(horse->refID);
		if (epoch != s_epoch || !s_playing) return;
		bool raining = HorseCoatWeather::Raining();
		if (epoch != s_epoch || !s_playing) return;
		unsigned revision = HorseCoatWeather::ContextRevision();
		if (raining != s_raining || revision != s_weatherRevision) {
			for (auto& slot : s_slots) { slot.coverTime = -1; slot.cover = Exposure::Unknown; }
			s_raining = raining; s_weatherRevision = revision;
		}
		if (s_raining) RefreshCover(epoch);
		if (epoch != s_epoch || !s_playing) return;
		if (Find(ridden)) Sample(ridden);
		if (epoch != s_epoch || !s_playing) return;
		for (unsigned i = 0, sampled = 0; i < kSlots && sampled < 8; ++i) {
			unsigned id = s_slots[s_cursor].id;
			s_cursor = (s_cursor + 1) % kSlots;
			if (!id || id == ridden) continue;
			Sample(id);
			if (epoch != s_epoch || !s_playing) return;
			++sampled;
		}
	}
	void Forget(unsigned id)
	{
		Operation operation;
		InvalidateBrush();
		if (auto* slot = Find(id)) *slot = {};
		s_states.erase(id); s_beforeLoad.erase(id);
		HorseCoatMaterial::Clear(id);
	}
	void Save(NVSESerializationInterface* ser)
	{
		struct Row { unsigned id, dirt; } rows[HorseCoatPolicy::kMaxSaved];
		unsigned count = 0;
		for (const auto& entry : s_states) if (unsigned dirt = HorseCoatPolicy::SaveDirt(entry.second))
			rows[count++] = { entry.first, dirt };
		unsigned epoch = s_epoch;
		if (!ser || !ser->OpenRecord('HCOA', 1) || epoch != s_epoch) return;
		ser->WriteRecord32(count);
		for (unsigned i = 0; i < count && epoch == s_epoch; ++i) {
			ser->WriteRecord32(rows[i].id); ser->WriteRecord32(rows[i].dirt);
		}
	}
	bool LoadRecord(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		Operation operation;
		InvalidateBrush();
		Rebase();
		if (!ser || version != 1) return false;
		if (!s_load.ClaimRecord()) { Log("horse coat: ignored duplicate record"); return true; }
		unsigned epoch = s_epoch;
		unsigned count = length >= 4 ? ser->ReadRecord32() : 0;
		if (!HorseCoatPolicy::RecordShape(version, length, count)) {
			Log("horse coat: rejected malformed record count=%u length=%u", count, length);
			return true;
		}
		for (unsigned i = 0; i < count; ++i) {
			UInt32 id = ser->ReadRecord32(), dirt = ser->ReadRecord32(), resolved = 0;
			if (epoch != s_epoch) return true;
			if (!id || dirt > 10000) continue;
			bool valid = ser->ResolveRefID(id, &resolved);
			if (epoch != s_epoch) return true;
			if (!valid || !resolved || s_states.count(resolved)) continue;
			State state; state.dirt = dirt / 10000.0f;
			s_states.emplace(resolved, state);
			Observe(resolved);
		}
		Log("horse coat: loaded %u/%u dirt records; transient wetness and sweat cleared", (unsigned)s_states.size(), count);
		return true;
	}
	void PrepareLoad()
	{
		ResetVisuals();
		s_load.CallbackStarted(); s_states.clear();
	}
	void ClearPersistent(bool loadingSave)
	{
		if (loadingSave && s_load.SyntheticNewGame()) { InvalidateBrush(); Rebase(); s_states.clear(); return; }
		ResetVisuals(); s_states.clear(); s_beforeLoad.clear(); s_load.Reset();
	}
	void OnWorldReset(bool loadingSave)
	{
		if (loadingSave) { s_beforeLoad = s_states; s_load.BeginAttempt(); }
		else { s_states.clear(); s_beforeLoad.clear(); s_load.Reset(); }
		ResetVisuals();
	}
	void OnPostLoad(bool succeeded)
	{
		auto action = s_load.Finish(succeeded);
		if (action == HorseTackPolicy::kLoadFinishRestore) s_states = s_beforeLoad;
		else if (action == HorseTackPolicy::kLoadFinishClear) s_states.clear();
		if (action != HorseTackPolicy::kLoadFinishNone) s_beforeLoad.clear();
		ResetVisuals();
		for (const auto& entry : s_states) Observe(entry.first);
	}
}
