#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "HorseCamp.h"
#include "HorseCampPolicy.h"
#include "HorseOwnership.h"
#include "HorseAppearance.h"
#include "HorseHoofSurface.h"
#include "HavokBodyApi.h"
#include "SceneQueries.h"
#include "SceneApi.h"
#include "MaterialApi.h"
#include "Config.h"
#include "Log.h"
#include <cmath>
#include <cfloat>

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::HorseCamp
{
	struct Scene
	{
		unsigned id = 0, type = 0, baseID = 0, cellID = 0, flags = 0, stage = 0;
		std::uintptr_t actor = 0, root = 0, cell = 0, world = 0, land = 0, cellMap = 0;
		std::uintptr_t tes = 0, interior = 0, activeWorld = 0, physics = 0, havok = 0;
		NiVector3 position;
	};
	static Scene s_scene;
	static Snapshot s_snapshot, s_diagnostic;
	static float s_poll = 0;
	static unsigned s_epoch = 0, s_active = 0;
	static bool s_busy = false, s_interrupted = false, s_paused = false;
	struct Operation
	{
		Operation() { s_busy = true; s_interrupted = false; }
		~Operation() { s_busy = false; }
	};
	void Reset()
	{
		++s_epoch;
		s_scene = {}; s_snapshot = {}; s_diagnostic = {}; s_active = 0; s_poll = 0; s_paused = false;
	}
	static bool Live(unsigned id, unsigned epoch)
	{
		return !s_interrupted && epoch == s_epoch && s_cfgGlobal.horseSocialInteractions
			&& id && HorseOwnership::ActiveHorseRefID() == id && HorseOwnership::IsStabled(id);
	}
	static Actor* Resolve(unsigned id, unsigned epoch)
	{
		auto* form = id ? LookupForm(id) : nullptr;
		auto same = [&]() { return Live(id, epoch) && LookupForm(id) == form && Live(id, epoch); };
		if (!form || !same() || !form->GetIsReference() || !same() || !form->IsActor() || !same()) return nullptr;
		auto* horse = static_cast<Actor*>(form);
		bool disabled = horse->GetDisabled();
		if (!same() || disabled || horse->IsDeleted() || horse->GetDead() || !horse->baseForm) return nullptr;
		return HorseAppearance::IsBase(horse->baseForm->refID) ? horse : nullptr;
	}
	static bool CapturePassive(Actor* horse, Scene& out, Reason* reason = nullptr)
	{
		if (reason) *reason = Reason::HorseUnavailable;
		if (!horse || horse->IsDeleted() || horse->GetDead() || !horse->baseForm
			|| !horse->GetRefNiNode() || !horse->parentCell) return false;
		auto* cell = horse->parentCell;
		auto* tes = TES::GetSingleton();
		auto* physics = bhkWorldM::GetSingleton();
		if (reason) *reason = Reason::CellUnavailable;
		if (cell->IsInterior() || cell->loadingStage != TESObjectCELL::kState_Attached
			|| !cell->land) return false;
		if (reason) *reason = Reason::WorldUnavailable;
		if (!tes || !physics || !physics->refObject || !cell->worldSpace
			|| !cell->worldSpace->cellMap
			|| tes->currentInterior || tes->currentWrldspc != cell->worldSpace) return false;
		out.id = horse->refID; out.type = horse->typeID;
		out.baseID = horse->baseForm->refID; out.cellID = cell->refID;
		out.flags = cell->cellFlags; out.stage = cell->loadingStage;
		out.actor = reinterpret_cast<std::uintptr_t>(horse);
		out.root = reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode());
		out.cell = reinterpret_cast<std::uintptr_t>(cell); out.world = reinterpret_cast<std::uintptr_t>(cell->worldSpace);
		out.cellMap = reinterpret_cast<std::uintptr_t>(cell->worldSpace->cellMap);
		out.land = reinterpret_cast<std::uintptr_t>(cell->land); out.position = horse->position;
		out.tes = reinterpret_cast<std::uintptr_t>(tes); out.interior = reinterpret_cast<std::uintptr_t>(tes->currentInterior);
		out.activeWorld = reinterpret_cast<std::uintptr_t>(tes->currentWrldspc);
		out.physics = reinterpret_cast<std::uintptr_t>(physics); out.havok = reinterpret_cast<std::uintptr_t>(physics->refObject);
		return std::isfinite(out.position.x) && std::isfinite(out.position.y) && std::isfinite(out.position.z);
	}
	static bool Capture(unsigned id, unsigned epoch, Scene& out, Reason* reason = nullptr)
	{
		return CapturePassive(Resolve(id, epoch), out, reason);
	}
	static bool Same(const Scene& a, const Scene& b)
	{
		return a.id == b.id && a.type == b.type && a.baseID == b.baseID && a.cellID == b.cellID && a.flags == b.flags
			&& a.stage == b.stage && a.actor == b.actor && a.root == b.root && a.cell == b.cell
			&& a.world == b.world && a.land == b.land && a.cellMap == b.cellMap && a.tes == b.tes && a.interior == b.interior
			&& a.activeWorld == b.activeWorld && a.physics == b.physics && a.havok == b.havok;
	}
	static bool Settled(const Scene& a, const Scene& b)
	{
		float dx = a.position.x - b.position.x, dy = a.position.y - b.position.y;
		float dz = a.position.z - b.position.z;
		return Same(a, b) && dx * dx + dy * dy + dz * dz < 1;
	}
	static bool Current(const Scene& before, unsigned epoch)
	{
		Scene now;
		return Capture(before.id, epoch, now) && Same(now, before)
			&& now.position.x == before.position.x && now.position.y == before.position.y
			&& now.position.z == before.position.z && Live(before.id, epoch);
	}
	static Snapshot Observe(const Scene& scene, unsigned epoch)
	{
		Snapshot changed;
		changed.reason = Reason::SceneChanged;
		Snapshot out = changed;
		auto* horse = Resolve(scene.id, epoch);
		if (!horse || !Current(scene, epoch)) return out;
		float scale = horse->GetScale();
		if (!Current(scene, epoch)) return out;
		if (!std::isfinite(scale) || scale <= 0 || scale > 10) {
			out.reason = Reason::InvalidScale; return out;
		}
		horse = Resolve(scene.id, epoch);
		if (!horse || !Current(scene, epoch)) return out;
		unsigned filter = VehicleFilterInfo(horse, LAYER_CAMERAPICK);
		if (!Current(scene, epoch)) return out;
		if (!(filter >> 16)) { out.reason = Reason::NoCollisionGroup; return out; }
		GroundProbePolicy policy;
		policy.above = 24 * scale; policy.below = 48 * scale;
		float ground = 0;
		GroundContactTrace trace;
		horse = Resolve(scene.id, epoch);
		if (!horse || !Current(scene, epoch)) return out;
		bool hit = SceneQueries::ProbeGroundSelected({}, { scene.position, filter, horse, nullptr, &policy },
			{ &ground, nullptr, nullptr, nullptr, nullptr, nullptr, &trace });
		if (!Current(scene, epoch)) return out;
		out.hitLayer = trace.layer; out.hitOwnerID = trace.ownerRefID;
		if (!hit || !trace.valid || !std::isfinite(ground)) {
			out.reason = Reason::GroundMiss; return out;
		}
		out.groundGap = scene.position.z - ground; out.normalZ = trace.normal.z;
		if (std::fabs(scene.position.z - ground) > 24 * scale || !std::isfinite(trace.normal.z)
			|| trace.normal.z < 0.65f || trace.layer != LAYER_TERRAIN || trace.ownerRefID) {
			out.reason = Reason::UnsupportedSurface; return out;
		}
		horse = Resolve(scene.id, epoch);
		if (!horse || !Current(scene, epoch)) return out;
		auto* mapped = horse->parentCell->worldSpace->GetCellAtPos(scene.position.PS());
		if (!Current(scene, epoch)) return out;
		if (reinterpret_cast<std::uintptr_t>(mapped) != scene.cell) {
			out.reason = Reason::CellMismatch; return out;
		}
		horse = Resolve(scene.id, epoch);
		if (!horse || !Current(scene, epoch)) return out;
		float water = -FLT_MAX;
		bool wet = SceneQueries::ProbeWaterHeight(scene.position, horse->parentCell, water);
		if (!Current(scene, epoch)) return out;
		horse = Resolve(scene.id, epoch);
		if (!horse || !Current(scene, epoch)) return out;
		mapped = horse->parentCell->worldSpace->GetCellAtPos(scene.position.PS());
		if (!Current(scene, epoch)) return out;
		if (reinterpret_cast<std::uintptr_t>(mapped) != scene.cell) {
			out.reason = Reason::CellMismatch; return out;
		}
		out.observed = true;
		if (wet && water >= ground - 2 * scale) { out.reason = Reason::Water; return out; }
		horse = Resolve(scene.id, epoch);
		if (!horse || !Current(scene, epoch)) { out.observed = false; return out; }
		//native land lookup checks cell bounds; tes lookup 0x457720 has an x-only texture cache
		auto* texture = ThisCall<TESLandTexture*>(0x53A5E0, horse->parentCell->land, &scene.position);
		if (!texture || texture->typeID != kFormType_TESLandTexture) {
			out.observed = false; out.reason = Reason::NoTexture; return out;
		}
		out.landTextureID = texture->refID;
		unsigned material = texture->materialType;
		bool grass = !texture->grasses.Empty();
		if (!Current(scene, epoch)) return changed;
		auto* found = LookupForm(out.landTextureID);
		if (!Live(scene.id, epoch) || found != texture || found->typeID != kFormType_TESLandTexture) return changed;
		texture = static_cast<TESLandTexture*>(found);
		if (texture->materialType != material || !texture->grasses.Empty() != grass) return changed;
		if (!Current(scene, epoch)) return changed;
		out.reason = !grass ? Reason::NoGrass : HorseHoofSurface::Snow(out.landTextureID)
			? Reason::Snow : material != kHavokDirt && material != kHavokSand
			? Reason::WrongMaterial : Reason::Available;
		out.forage = out.reason == Reason::Available;
		return out;
	}
	const char* ReasonText(Reason reason)
	{
		switch (reason) {
		case Reason::HorseUnavailable: return "horse unavailable";
		case Reason::CellUnavailable: return "interior, detached cell or missing LAND";
		case Reason::WorldUnavailable: return "world or physics unavailable";
		case Reason::Settling: return "position has not stayed settled";
		case Reason::SceneChanged: return "scene changed during query";
		case Reason::InvalidScale: return "invalid horse scale";
		case Reason::NoCollisionGroup: return "no actor collision group";
		case Reason::GroundMiss: return "ground query missed or unavailable";
		case Reason::UnsupportedSurface: return "support is not nearby natural terrain";
		case Reason::CellMismatch: return "position maps to a different cell";
		case Reason::Water: return "ground is underwater";
		case Reason::NoTexture: return "native LAND texture unavailable";
		case Reason::NoGrass: return "terrain texture has no grass";
		case Reason::WrongMaterial: return "terrain is not dirt or sand";
		case Reason::Snow: return "snow terrain";
		case Reason::Available: return "forage available";
		default: return "not sampled";
		}
	}
	Snapshot Read(unsigned id)
	{
		Snapshot out;
		if (!id || !HorseOwnership::IsStabled(id)) return out;
		out.personality = HorsePersonality::FromTraits(HorseOwnership::Experience(id));
		out.active = HorseOwnership::ActiveHorseRefID() == id;
		if (s_cfgGlobal.horseSocialInteractions && id == s_active && out.active) {
			const auto& snapshot = s_paused ? s_diagnostic : s_snapshot;
			out.observed = snapshot.observed; out.forage = snapshot.forage;
			out.landTextureID = snapshot.landTextureID;
			out.reason = snapshot.reason;
			out.hitLayer = snapshot.hitLayer; out.hitOwnerID = snapshot.hitOwnerID;
			out.groundGap = snapshot.groundGap; out.normalZ = snapshot.normalZ;
			out.current = !s_paused && snapshot.current;
		}
		return out;
	}
	bool Applies(unsigned id)
	{
		return s_cfgGlobal.horseSocialInteractions && HorseOwnership::IsStabled(id);
	}
	float Delay(unsigned id, unsigned cycle, bool first)
	{
		return Applies(id)
			? HorseCampPolicy::Delay(HorseOwnership::Experience(id), cycle, first)
			: HorseIdlePolicy::Delay(id, cycle, first);
	}
	std::uint8_t Select(unsigned id, unsigned cycle, std::uint8_t previous)
	{
		auto snapshot = Read(id);
		return Applies(id)
			? HorseCampPolicy::Select(HorseOwnership::Experience(id), cycle, previous, snapshot.current && snapshot.forage)
			: HorseIdlePolicy::Select(id, cycle, previous);
	}
	static void Publish(unsigned id, const Snapshot& next)
	{
		if (next.reason != s_diagnostic.reason || next.forage != s_diagnostic.forage
			|| next.landTextureID != s_diagnostic.landTextureID)
			Log("horse camp: %08X forage=%u land=%08X reason=%s layer=%u owner=%08X gap=%.3f normalZ=%.3f",
				id, next.forage ? 1u : 0u, next.landTextureID, ReasonText(next.reason),
				next.hitLayer, next.hitOwnerID, next.groundGap, next.normalZ);
		s_snapshot = next;
		s_diagnostic = next;
	}
	void Update(float dt, bool gameplay)
	{
		if (s_busy) { s_interrupted = true; return; }
		Operation operation;
		unsigned id = HorseOwnership::ActiveHorseRefID();
		if (!s_cfgGlobal.horseSocialInteractions || !id || !HorseOwnership::IsStabled(id)) { Reset(); return; }
		if (id != s_active) { Reset(); s_active = id; }
		if (!gameplay) {
			++s_epoch;
			s_scene = {}; s_snapshot = {}; s_poll = 0; s_paused = true;
			return;
		}
		s_paused = false;
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.25f) { Reset(); return; }
		if (s_scene.id) {
			unsigned epoch = s_epoch;
			auto* form = LookupForm(id);
			Scene now;
			bool same = Live(id, epoch) && reinterpret_cast<std::uintptr_t>(form) == s_scene.actor
				&& form->typeID == s_scene.type && CapturePassive(static_cast<Actor*>(form), now)
				&& Settled(now, s_scene);
			if (!same) { s_scene = {}; s_snapshot = {}; }
			if (!Live(id, epoch)) return;
		}
		s_poll += dt;
		if (s_poll < 1) return;
		s_poll = 0;
		unsigned epoch = s_epoch;
		s_snapshot = {};
		Scene scene;
		Reason failure = Reason::HorseUnavailable;
		if (!Capture(id, epoch, scene, &failure)) {
			if (!Live(id, epoch)) return;
			s_snapshot.reason = failure; Publish(id, s_snapshot); s_scene = {}; return;
		}
		//the frame cache must use the same settling tolerance as the one-second sampler
		bool settled = Settled(scene, s_scene);
		s_scene = scene;
		Snapshot next = settled ? Observe(scene, epoch) : Snapshot{};
		if (!settled) next.reason = Reason::Settling;
		if (!Live(id, epoch)) return;
		next.current = settled;
		Publish(id, next);
	}
}
