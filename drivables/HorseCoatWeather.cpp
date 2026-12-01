#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameSettings.h"
#include "HorseCoatWeather.h"
#include "HorseAppearance.h"
#include "HavokBodyApi.h"
#include "SceneQueries.h"
#include "SceneApi.h"
#include <cmath>
#include <cstdint>

namespace Drivables::HorseCoatWeather
{
	constexpr float kWithersHeight = 110;
	constexpr float kCoverRange = 4096;
	constexpr unsigned kMaximumGrid = 31;
	static bool s_busy = false, s_interrupted = false;
	struct Operation
	{
		Operation() { s_busy = true; s_interrupted = false; }
		~Operation() { s_busy = false; }
	};
	struct Scene
	{
		std::uintptr_t actor = 0, root = 0, cell = 0, world = 0;
		unsigned cellID = 0, baseID = 0;
		NiVector3 position;
		bool interior = false;
	};
	struct RainContext
	{
		TES* tes = nullptr;
		TESObjectCELL* interior = nullptr;
		TESWorldSpace* space = nullptr;
		Sky* sky = nullptr;
		TESWeather* weather = nullptr;
		TESWeather* previous = nullptr;
		bhkWorldM* physics = nullptr;
		hkReferencedObject* havok = nullptr;
		GridCellArray* grid = nullptr;
		TESObjectCELL** cells = nullptr;
		TESObjectCELL* centre = nullptr;
		TESWorldSpace* centreWorld = nullptr;
		unsigned centreID = 0, centreFlags = 0, centreStage = 0;
		unsigned size = 0, setting = 0;
	};
	static RainContext s_context;
	static unsigned s_revision = 1;
	static bool Enter()
	{
		if (!s_busy) return true;
		s_interrupted = true;
		return false;
	}
	static bool Finite(const NiVector3& point)
	{
		return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
	}
	static Actor* Resolve(unsigned id)
	{
		auto* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference() || s_interrupted) return nullptr;
		if (LookupForm(id) != form || s_interrupted || !form->IsActor()) return nullptr;
		if (LookupForm(id) != form || s_interrupted) return nullptr;
		auto* horse = static_cast<Actor*>(form);
		bool disabled = horse->GetDisabled();
		if (disabled || LookupForm(id) != form || s_interrupted) return nullptr;
		return !horse->IsDeleted() && !horse->GetDead() && horse->baseForm
			&& HorseAppearance::IsBase(horse->baseForm->refID) ? horse : nullptr;
	}
	static bool Capture(unsigned id, Scene& scene)
	{
		auto* horse = Resolve(id);
		if (!horse || !horse->GetRefNiNode() || !horse->parentCell) return false;
		auto* cell = horse->parentCell;
		if (cell->loadingStage != TESObjectCELL::kState_Attached) return false;
		scene.actor = reinterpret_cast<std::uintptr_t>(horse);
		scene.root = reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode());
		scene.cell = reinterpret_cast<std::uintptr_t>(cell);
		scene.world = reinterpret_cast<std::uintptr_t>(cell->worldSpace);
		scene.cellID = cell->refID;
		scene.baseID = horse->baseForm->refID;
		scene.position = horse->position;
		scene.interior = cell->IsInterior();
		return Finite(scene.position) && !s_interrupted;
	}
	static bool Current(unsigned id, const Scene& before)
	{
		Scene now;
		return Capture(id, now) && now.actor == before.actor && now.root == before.root
			&& now.cell == before.cell && now.cellID == before.cellID && now.world == before.world
			&& now.baseID == before.baseID && now.interior == before.interior
			&& now.position.x == before.position.x && now.position.y == before.position.y
			&& now.position.z == before.position.z;
	}
	static unsigned GridSize()
	{
		return reinterpret_cast<Setting*>(kINIS_uGridsToLoad_General)->data.uint;
	}
	static RainContext ReadContext()
	{
		RainContext out;
		out.tes = TES::GetSingleton();
		out.sky = Sky::Get();
		out.physics = bhkWorldM::GetSingleton();
		if (out.tes) {
			out.interior = out.tes->currentInterior;
			out.space = out.tes->currentWrldspc;
			out.grid = out.tes->gridCellArray;
		}
		if (out.grid) { out.cells = out.grid->gridCells; out.size = out.grid->gridSize; }
		if (out.physics) out.havok = out.physics->refObject;
		if (out.sky) { out.weather = out.sky->currWeather; out.previous = out.sky->transWeather; }
		out.setting = GridSize();
		if (out.cells && out.size && out.size <= kMaximumGrid && (out.size & 1)
			&& out.size == out.setting) {
			unsigned centre = out.size / 2;
			//0x4ba490 flattens x * gridSize + y; this final identity check must not call out
			out.centre = out.cells[centre * out.size + centre];
			if (out.centre) {
				out.centreWorld = out.centre->worldSpace;
				out.centreID = out.centre->refID;
				out.centreFlags = out.centre->cellFlags;
				out.centreStage = out.centre->loadingStage;
			}
		}
		return out;
	}
	static bool Same(const RainContext& a, const RainContext& b)
	{
		return a.tes == b.tes && a.interior == b.interior && a.space == b.space
			&& a.sky == b.sky && a.weather == b.weather && a.previous == b.previous
			&& a.physics == b.physics && a.havok == b.havok && a.grid == b.grid
			&& a.cells == b.cells && a.size == b.size && a.setting == b.setting
			&& a.centre == b.centre && a.centreWorld == b.centreWorld && a.centreID == b.centreID
			&& a.centreFlags == b.centreFlags && a.centreStage == b.centreStage;
	}
	static void Observe(const RainContext& context)
	{
		if (Same(context, s_context)) return;
		s_context = context;
		++s_revision;
	}
	static bool Current(const RainContext& before)
	{
		return !s_interrupted && Same(ReadContext(), before);
	}
	static bool CaptureWorld(RainContext& world)
	{
		world = ReadContext();
		if (!world.tes || !world.sky || !world.physics || world.interior || !world.space
			|| !world.havok || !world.centre || world.centreWorld != world.space
			|| (world.centreFlags & TESObjectCELL::kCellFlag_IsInterior)
			|| world.centreStage != TESObjectCELL::kState_Attached) return false;
		unsigned centre = world.size / 2;
		//0x458440 uses this bounded native getter; sdk position helpers do not expose grid xy
		auto** entry = ThisCall<TESObjectCELL**>(0x4BA490, world.grid, centre, centre);
		return Current(world) && entry && *entry == world.centre;
	}
	bool Raining()
	{
		if (!Enter()) return false;
		Operation operation;
		RainContext before = ReadContext();
		Observe(before);
		if (!before.sky) return false;
		float fraction = before.sky->weatherPercent;
		if (!std::isfinite(fraction)) return false;
		//native rain predicate includes both weather transition tails; sdk helper does not
		bool rain = ThisCall<bool>(0x59E950, before.sky);
		RainContext after = ReadContext();
		Observe(after);
		return !s_interrupted && Same(before, after)
			&& after.sky->weatherPercent == fraction && rain;
	}
	unsigned ContextRevision() { return s_revision; }
	Exposure Probe(unsigned id, float scale)
	{
		if (!Enter()) return Exposure::Unknown;
		Operation operation;
		if (!std::isfinite(scale) || scale <= 0 || scale > 10) return Exposure::Unknown;
		Scene scene;
		if (!Capture(id, scene)) return Exposure::Unknown;
		if (scene.interior) return Exposure::Covered;
		RainContext world;
		if (!CaptureWorld(world) || reinterpret_cast<std::uintptr_t>(world.space) != scene.world
			|| !Current(id, scene)) return Exposure::Unknown;
		auto* horse = Resolve(id);
		if (!horse || reinterpret_cast<std::uintptr_t>(horse) != scene.actor) return Exposure::Unknown;
		//native pathpick excludes actor layers; keep the horse's nonzero collision group
		unsigned filter = VehicleFilterInfo(horse, LAYER_PATHPICK);
		if (!(filter >> 16) || !Current(id, scene) || !Current(world)) return Exposure::Unknown;
		NiVector3 from = scene.position;
		from.z += kWithersHeight * scale;
		NiVector3 to = from;
		to.z += kCoverRange;
		if (!Finite(from) || !Finite(to) || to.z <= from.z) return Exposure::Unknown;
		float fraction = 1;
		UInt32 actorHit = 0;
		bool complete = false;
		bool hit = SceneQueries::ProbeRay({}, { from, to, filter, false },
			{ &fraction, &actorHit, nullptr, nullptr, nullptr, nullptr, &complete });
		if (!Current(id, scene) || !Current(world) || !complete || actorHit) return Exposure::Unknown;
		if (hit && (!std::isfinite(fraction) || fraction < 0 || fraction > 1)) return Exposure::Unknown;
		return hit ? Exposure::Covered : Exposure::Open;
	}
}
