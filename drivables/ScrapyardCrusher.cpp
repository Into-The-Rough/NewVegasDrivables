#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "internal/netimmerse.h"
#include "ScrapyardCrusher.h"
#include "KitFits.h"
#include "GlassDamageRuntime.h"
#include "HeadlightRuntime.h"
#include "ScrapyardCrusherPolicy.h"
#include "ScrapyardCrusherFx.h"
#include "ScrapyardCrusherTally.h"
#include "VehicleGarage.h"
#include "VehicleReference.h"
#include "VehicleRemoval.h"
#include "BootAccess.h"
#include "CowboyLasso.h"
#include "Trailer.h"
#include "VehicleProfiles.h"
#include "VehicleServicePolicy.h"
#include "PluginFiles.h"
#include "WorldDistribution.h"
#include "OneBody.h"
#include "SpawnRetirement.h"
#include "RideApi.h"
#include "SeatOccupancy.h"
#include "ReferenceMoveApi.h"
#include "SceneApi.h"
#include "HudApi.h"
#include "Log.h"
#include "../audio/SoundPlayback.h"
#include <algorithm>
#include <vector>
#include <cmath>
#include <cstdio>

namespace Drivables::ScrapyardCrusher {
	namespace Policy = ScrapyardCrusherPolicy;
	constexpr UInt32 kFrame = 0xFA8, kHead = 0xFA9, kControls = 0xFAA, kCrushed = 0xFAB;
	constexpr UInt32 kCaps = 0xF, kScrapMetal = 0x31944;
	constexpr UInt8 kPending = 0xFF;
	constexpr unsigned kMaxChildren = 48;
	constexpr unsigned kMaxSubtree = 512;
	constexpr unsigned kMaxPeople = 16;
	constexpr float kSearchRange = 900.0f;
	constexpr const char* kPressDown = "sound\\fx\\obj\\obj_steelpress_forward.wav";
	constexpr const char* kPressUp = "sound\\fx\\obj\\obj_steelpress_backward.wav";
	constexpr const char* kCrunches = "sound\\fx\\phy\\metal\\vehicle_solid_l\\";
	constexpr const char* kSlam = "sound\\fx\\drs\\drs_metalheavysingle_01_close.wav";

	enum Phase {
		Idle,
		Prompt,
		Settle,
		Lower,
		Hold,
		Raise
	};

	struct Child {
		NiAVObject* node;
		UInt16 slot;
		NiMatrix33 rotate;
		NiVector3 translate;
	};

	struct Press {
		NiVector3 at;
		float cosine, sine, bed;
	};

	struct Car {
		UInt32 id = 0;
		float x[4] = {}, y[4] = {};
		float roof = 0, length = 0;
		//the base bounds in the car's own frame, scaled: half extents, centre and underside
		float halfWidth = 0, halfLength = 0, centreX = 0, centreY = 0, under = 0;
	};

	//one vehicle under the head
	struct Load {
		UInt32 id, base;
		uintptr_t identity;
		Policy::Quote quote;
		UInt32 bonus, cargo, released;
		float roof, ground, length;
		bool contacted, reached, wreck;
		NiNode* node;
		unsigned childCount;
		Child children[kMaxChildren];
	};

	static Phase s_phase;
	static UInt32 s_world, s_generation;
	static UInt8 s_button = kPending;
	static float s_elapsed, s_crunch, s_roof, s_bottom, s_from, s_scale, s_unseen, s_peopleWait;
	static NiAVObject* s_headNode;
	static float s_headRest;
	static std::vector<Load> s_loads;
	static std::vector<UInt32> s_skipped;
	static unsigned s_loadCount;
	static UInt32 s_hintVehicle;
	static bool s_caughtSaid;
	static Sound s_press, s_hit;
	static bool s_updating;
	static char s_message[640], s_name[64];
	//the sdk declares these primitives in its unlinked gameapi/gameobjects translation units
	static const _ShowMessageBox Show = (_ShowMessageBox)0x703E80;

	static UInt32 Own(UInt32 low)
	{
		static UInt8 index = 0xFF;
		if (index == 0xFF) index = PluginFiles::FullIndex("New Vegas Drivables.esm");
		return index == 0xFF ? 0 : (UInt32(index) << 24) | low;
	}

	static TESObjectREFR* Reference(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	static bool SameVehicle(const Load& load)
	{
		if (s_world != SpawnedActorWorld()) return false;
		TESObjectREFR* ref = Reference(load.id);
		return ref && (uintptr_t)ref == load.identity && ref->baseForm && ref->baseForm->refID == load.base;
	}

	bool Pressing(TESObjectREFR* vehicle)
	{
		if (!vehicle || s_phase != Lower) return false;
		for (unsigned i = 0; i < s_loadCount; ++i) {
			const Load& load = s_loads[i];
			if (load.reached && load.id == vehicle->refID && load.identity == (uintptr_t)vehicle) return SameVehicle(load);
		}
		return false;
	}

	static bool PressFrame(Press& press)
	{
		TESObjectREFR* frame = Reference(Own(kFrame));
		if (!frame || frame->GetDisabled()) return false;
		press.at = frame->position;
		press.cosine = std::cos(frame->rotation.z);
		press.sine = std::sin(frame->rotation.z);
		press.bed = frame->position.z + Policy::kBedTop;
		return true;
	}

	static void ToPress(const Press& press, float wx, float wy, float& x, float& y)
	{
		float dx = wx - press.at.x, dy = wy - press.at.y;
		x = dx * press.cosine - dy * press.sine;
		y = dx * press.sine + dy * press.cosine;
	}

	static NiVector3 World(const NiTransform& t, float x, float y, float z)
	{
		const auto& m = t.rotate.cr;
		return {t.translate.x + t.scale * (m[0][0] * x + m[0][1] * y + m[0][2] * z),
			t.translate.y + t.scale * (m[1][0] * x + m[1][1] * y + m[1][2] * z),
			t.translate.z + t.scale * (m[2][0] * x + m[2][1] * y + m[2][2] * z)};
	}

	static bool Measure(const Press& press, UInt32 id, Car& car)
	{
		TESObjectREFR* ref = Reference(id);
		NiAVObject* node = ref && !ref->GetDisabled() ? (NiAVObject*)GetVehicleNode(ref) : nullptr;
		TESBoundObject* base = ref ? (TESBoundObject*)ref->baseForm : nullptr;
		if (!node || !base) return false;
		const SInt16* b = base->bounds;
		if (b[3] <= b[0] || b[4] <= b[1] || b[5] <= b[2]) return false;
		const NiTransform& t = node->m_transformWorld;
		car.id = id;
		car.roof = -1e9f;
		for (int i = 0; i < 8; ++i) {
			NiVector3 p = World(t, b[i & 1 ? 3 : 0], b[i & 2 ? 4 : 1], b[i & 4 ? 5 : 2]);
			car.roof = (std::max)(car.roof, p.z - press.bed);
			if (i < 4) ToPress(press, p.x, p.y, car.x[i], car.y[i]);
		}
		car.length = (std::max)(b[3] - b[0], b[4] - b[1]) * t.scale;
		car.halfWidth = (b[3] - b[0]) * 0.5f * t.scale;
		car.halfLength = (b[4] - b[1]) * 0.5f * t.scale;
		car.centreX = (b[3] + b[0]) * 0.5f * t.scale;
		car.centreY = (b[4] + b[1]) * 0.5f * t.scale;
		car.under = b[2] * t.scale;
		return std::isfinite(car.roof);
	}

	static const Config* BedProfile(TESObjectREFR* ref)
	{
		if (!ref || !ref->baseForm || ref->IsDeleted() || ref->GetDisabled()) return nullptr;
		if (auto* profile = ProfileForVehicle(ref)) return profile;
		//a hulk swap leaves a separate reference with the profile's wreck base
		if (ref->typeID != kFormType_TESObjectREFR) return nullptr;
		for (const auto& entry : VehicleProfiles::Entries()) {
			const auto& config = entry.cfg;
			if (!config.hulkLow || config.livingMount) continue;
			UInt32 base = config.qualifiedForms ? config.hulkLow : (entry.formID & 0xFF000000) | config.hulkLow;
			if (base == ref->baseForm->refID) return &config;
		}
		return nullptr;
	}

	static bool Crushable(TESObjectREFR* ref)
	{
		auto* profile = BedProfile(ref);
		return profile && !profile->livingMount;
	}

	static bool Wreck(TESObjectREFR* ref)
	{
		return !ProfileForVehicle(ref) || VehicleWrecked(ref->refID);
	}

	static void Nearby(const Press& press, std::vector<UInt32>& ids)
	{
		ids.reserve(128);
		auto tes = TES::GetSingleton();
		auto grid = tes && !tes->currentInterior ? tes->gridCellArray : nullptr;
		if (!grid || !grid->gridCells || !grid->gridSize || grid->gridSize > 15) return;
		for (auto it = grid->Begin(); (bool)it; ++it) {
			TESObjectCELL* cell = *it;
			if (!cell || !cell->IsAttached()) continue;
			cell->RefLockEnter();
			for (auto refs = cell->objectList.Begin(); (bool)refs; ++refs) {
				TESObjectREFR* ref = *refs;
				if (!ref) continue;
				float dx = ref->position.x - press.at.x, dy = ref->position.y - press.at.y;
				if (dx * dx + dy * dy >= kSearchRange * kSearchRange || !Crushable(ref)) continue;
				ids.push_back(ref->refID);
			}
			cell->RefLockLeave();
		}
	}

	static void CarsOnBed(const Press& press, std::vector<Car>& cars)
	{
		std::vector<UInt32> ids;
		Nearby(press, ids);
		std::sort(ids.begin(), ids.end());
		ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
		for (UInt32 id : ids) {
			Car car;
			bool measured = Measure(press, id, car);
			bool on = measured && Policy::OnBed(car.x, car.y) && car.roof > -60 && car.roof < 600;
			Log("crusher: %08X near the bed, measured %d on it %d roof %.0f footprint %.0f/%.0f %.0f/%.0f %.0f/%.0f %.0f/%.0f",
				id, measured, on, car.roof, car.x[0], car.y[0], car.x[1], car.y[1], car.x[2], car.y[2], car.x[3], car.y[3]);
			if (on) cars.push_back(car);
		}
	}

	static const char* NameOf(UInt32 id)
	{
		TESObjectREFR* ref = Reference(id);
		auto* profile = BedProfile(ref);
		const char* name = profile ? VehicleServicePolicy::ConfiguredVehicleName(profile->promptText) : nullptr;
		return name && *name ? name : "vehicle";
	}

	static bool Occupied(UInt32 id)
	{
		return GetPlayerVehicle() == id || VehicleBusy(id) || RideVehicleRidden(id)
			|| VehicleDriver(id) || SeatOccupancy::Count(id);
	}

	static ScrapyardCrusherFx::Site Site(const Press& press)
	{
		return {press.at.x, press.at.y, press.bed, press.cosine, press.sine, VehicleReference(Reference(Own(kFrame)))};
	}

	static void Stop(Sound& sound)
	{
		SoundPlayback::StopLoopHandle(false, sound);
	}

	static NiAVObject* HeadNode()
	{
		TESObjectREFR* head = Reference(Own(kHead));
		NiAVObject* node = head && !head->GetDisabled() ? (NiAVObject*)head->GetRefNiNode() : nullptr;
		//a head loaded again comes back at rest
		if (node != s_headNode) {
			s_headNode = node;
			if (node) s_headRest = node->m_transformLocal.translate.z;
		}
		return node;
	}

	static void PlaceHead(float aboveBed)
	{
		NiAVObject* node = HeadNode();
		if (!node) return;
		node->m_transformLocal.translate.z = s_headRest - (Policy::kHeadRest - aboveBed);
		UpdateSceneObject((UInt8*)node);
	}

	static bool Collides(NiAVObject* object)
	{
		NiAVObject* stack[kMaxSubtree];
		unsigned depth = 0, seen = 0;
		stack[depth++] = object;
		while (depth) {
			NiAVObject* at = stack[--depth];
			if (at->m_collisionObject || ++seen > kMaxSubtree) return true;
			NiNode* node = at->GetNiNode();
			if (!node) continue;
			for (UInt16 i = 0; i < node->m_children.Size(); ++i)
				if (NiAVObject* child = node->m_children.data[i]) {
					if (depth == kMaxSubtree) return true;
					stack[depth++] = child;
				}
		}
		return false;
	}

	//the squash lives on the car's own children, never on a node with a havok body under it
	static void Grip(const Press& press, Load& load)
	{
		load.childCount = 0;
		TESObjectREFR* ref = Reference(load.id);
		NiAVObject* root = ref ? (NiAVObject*)GetVehicleNode(ref) : nullptr;
		load.node = root ? root->GetNiNode() : nullptr;
		if (!load.node) return;
		const NiTransform& t = load.node->m_transformWorld;
		float scale = t.scale > 0.001f ? t.scale : 1.0f;
		load.ground = t.rotate.cr[2][2] * (press.bed - t.translate.z) / scale;
		for (UInt16 i = 0; i < load.node->m_children.Size() && load.childCount < kMaxChildren; ++i) {
			NiAVObject* child = load.node->m_children.data[i];
			if (!child || Collides(child)) continue;
			Child& saved = load.children[load.childCount++];
			saved.node = child;
			saved.slot = i;
			saved.rotate = child->m_transformLocal.rotate;
			saved.translate = child->m_transformLocal.translate;
		}
	}

	static bool Gripped(const Load& load)
	{
		TESObjectREFR* ref = Reference(load.id);
		NiAVObject* root = ref && !ref->GetDisabled() ? (NiAVObject*)GetVehicleNode(ref) : nullptr;
		return load.node && root == load.node;
	}

	static bool Attached(const Load& load, Child& child)
	{
		if (child.slot < load.node->m_children.Size() && load.node->m_children.data[child.slot] == child.node) return true;
		for (UInt16 i = 0; i < load.node->m_children.Size(); ++i)
			if (load.node->m_children.data[i] == child.node) {
				child.slot = i;
				return true;
			}
		return false;
	}

	static void RestoreContact(Load& load)
	{
		if (!load.reached || !SameVehicle(load)) return;
		load.reached = false;
		VehicleReference car(Reference(load.id));
		auto* ref = car.Get();
		if (!ref || ref->GetDisabled()) return;
		ApplyGlassState(ref, VehicleGlassState(car.id));
		if (car.Get() && !ref->GetDisabled()) ApplyLampState(ref, LampMaskFor(car.id));
	}

	static void Squash(Load& load, float left)
	{
		if (left == 1.0f && load.reached) RestoreContact(load);
		if (!SameVehicle(load) || !Gripped(load)) return;
		for (unsigned i = 0; i < load.childCount; ++i) {
			Child& c = load.children[i];
			//a part detached since the grip may already be freed
			if (!Attached(load, c)) continue;
			NiTransform& local = c.node->m_transformLocal;
			local.rotate = c.rotate;
			for (int j = 0; j < 3; ++j) local.rotate.cr[2][j] = c.rotate.cr[2][j] * left;
			local.translate = c.translate;
			local.translate.z = load.ground + (c.translate.z - load.ground) * left;
		}
		UpdateSceneObject((UInt8*)load.node);
	}

	static void Release(bool restore)
	{
		for (unsigned i = 0; i < s_loadCount; ++i) {
			if (restore) Squash(s_loads[i], 1.0f);
			s_loads[i].node = nullptr;
			s_loads[i].childCount = 0;
		}
	}

	void Reset()
	{
		UInt32 generation = ++s_generation;
		bool updating = s_updating;
		s_updating = true;
		Phase phase = s_phase;
		s_phase = Idle;
		//a failed load can leave the current scene attached
		bool live = phase >= Settle && s_world == SpawnedActorWorld();
		Release(live && phase == Lower);
		if (live && generation == s_generation && s_headNode) PlaceHead(Policy::kHeadRest);
		Stop(s_press);
		Stop(s_hit);
		ScrapyardCrusherFx::Stop(live && generation == s_generation ? Reference(Own(kFrame)) : nullptr);
		s_button = kPending;
		s_elapsed = s_crunch = s_unseen = 0;
		s_headNode = nullptr;
		s_hintVehicle = 0;
		s_loadCount = 0;
		s_updating = updating;
	}

	static void __cdecl Callback()
	{
		//the script callback also writes the global getbuttonpressed result
		UInt8 button = CdeclCall<UInt8>(0x703FA0);
		if (s_phase == Prompt && s_world == SpawnedActorWorld()) s_button = button == 0 ? 0 : 1;
	}

	static void ClearBed()
	{
		TESObjectREFR* crushed = Reference(Own(kCrushed));
		s_unseen = 0;
		if (!crushed || crushed->GetDisabled()) return;
		VehicleReference slab(crushed);
		CdeclCall<void>(0x5AA5D0, crushed);
		if (!slab.Get()) return;
		CdeclCall<void>(0x5AA500, crushed, false);
		Log("crusher: crushed car cleared from the bed");
	}

	static void Skip(UInt32 id, const char* reason)
	{
		s_skipped.push_back(id);
		char text[160];
		snprintf(text, sizeof(text), "Skipped %s. %s", NameOf(id), reason);
		CornerMessage(text);
	}

	bool Activate(TESObjectREFR* target, TESObjectREFR* activator)
	{
		if (!target || target->refID != Own(kControls)) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (activator != player || s_updating || MessageMenu::Get()) return true;
		if (s_phase != Idle) {
			CornerMessage("The crusher is running.");
			return true;
		}
		Press press;
		if (!PressFrame(press)) return true;
		std::vector<Car> cars;
		CarsOnBed(press, cars);
		unsigned count = static_cast<unsigned>(cars.size());
		if (!count) {
			TESObjectREFR* crushed = Reference(Own(kCrushed));
			bool left = crushed && !crushed->GetDisabled();
			ClearBed();
			CornerMessage(left ? "The crusher bed is cleared." : "The crusher bed is empty.");
			return true;
		}
		s_loadCount = 0;
		s_skipped.clear();
		s_skipped.reserve(count);
		s_loads.resize(count);
		Policy::Quote total;
		UInt32 fitted = 0;
		int length = 0;
		for (unsigned i = 0; i < count; ++i) {
			TESObjectREFR* ref = Reference(cars[i].id);
			const char* reason = Crushable(ref) ? VehicleGarage::CrushRefusal(cars[i].id) : "Vehicle unavailable.";
			if (reason) {
				Skip(cars[i].id, reason);
				continue;
			}
			auto* profile = BedProfile(ref);
			Load& load = s_loads[s_loadCount++];
			load.released = 0;
			load.id = cars[i].id;
			load.cargo = BootAccess::Contents(load.id);
			load.contacted = load.reached = false;
			load.base = ref->baseForm->refID;
			load.identity = (uintptr_t)ref;
			load.wreck = Wreck(ref);
			load.quote = Policy::Price(profile ? profile->mass : 0, load.wreck);
			load.bonus = load.wreck ? 0 : KitFits::Salvage(load.id);
			load.quote.caps += load.bonus;
			load.node = nullptr;
			load.childCount = 0;
			total.caps += load.quote.caps;
			fitted += load.bonus;
			total.scrap += load.quote.scrap;
			if (length < (int)sizeof(s_name) - 1)
				length += snprintf(s_name + length, sizeof(s_name) - length, "%s%s", length ? ", " : "", NameOf(cars[i].id));
		}
		count = s_loadCount;
		if (!count) return true;
		char parts[64] = {};
		if (fitted) sprintf_s(parts, " Includes %u caps for fitted parts.", fitted);
		const char* warning = "Trailers unhitch first. Wrecks pay half, with no bonus for parts. Quest and essential captives go free. "
							  "Anyone on the bed or in a vehicle being crushed will be killed. Skipped vehicles and their occupants are spared. This cannot be undone.";
		if (count == 1)
			snprintf(s_message, sizeof(s_message),
				"Crush the %s?\n\nScrap value: %d caps and %d Scrap Metal.%s\n\n%s",
				s_name, total.caps, total.scrap, parts, warning);
		else
			snprintf(s_message, sizeof(s_message),
				"Crush these %u vehicles?\n\n%s\n\nScrap value: %d caps and %d Scrap Metal.%s\n\n%s",
				count, s_name, total.caps, total.scrap, parts, warning);
		s_phase = Prompt;
		s_elapsed = 0;
		s_world = SpawnedActorWorld();
		s_button = kPending;
		if (!Show(s_message, 0, 0, Callback, 0, 0x17, 0.0f, 0.0f, "Crush", "Cancel", nullptr)) Reset();
		return true;
	}

	static bool Standing(const Press& press, const Load& load, Car& car)
	{
		return SameVehicle(load) && Measure(press, load.id, car) && Policy::OnBed(car.x, car.y);
	}

	//a vehicle hanging off the bed is turned along it and set down inside its edges
	static void Seat(const Press& press, const Car& car)
	{
		TESObjectREFR* ref = Reference(car.id);
		TESObjectREFR* frame = Reference(Own(kFrame));
		if (!ref || !frame || !Policy::Protrudes(car.x, car.y)) return;
		float cx = (car.x[0] + car.x[1] + car.x[2] + car.x[3]) * 0.25f, cy = (car.y[0] + car.y[1] + car.y[2] + car.y[3]) * 0.25f;
		bool hull = OneBody::IsHull(car.id);
		float along = car.y[2] - car.y[0] < 0 ? -1.0f : 1.0f;
		float halfX = car.halfWidth, halfY = car.halfLength, x, y;
		if (!hull) {
			halfX = halfY = 0;
			for (int i = 0; i < 4; ++i) {
				halfX = (std::max)(halfX, std::fabs(car.x[i] - cx));
				halfY = (std::max)(halfY, std::fabs(car.y[i] - cy));
			}
		}
		float tx = Policy::Seated(cx, halfX, Policy::kBedHalfWidth), ty = Policy::Seated(cy, halfY, Policy::kBedHalfLength);
		if (hull) {
			x = tx - along * car.centreX;
			y = ty - along * car.centreY;
		} else {
			float ox, oy;
			ToPress(press, ref->position.x, ref->position.y, ox, oy);
			x = ox + tx - cx;
			y = oy + ty - cy;
		}
		NiVector3 place;
		place.x = press.at.x + x * press.cosine + y * press.sine;
		place.y = press.at.y - x * press.sine + y * press.cosine;
		place.z = press.bed + Policy::kSeatDrop - car.under;
		float heading = frame->rotation.z + (along < 0 ? 3.14159265f : 0);
		Log("crusher: %08X hangs off the bed at %.0f/%.0f, set down at %.0f/%.0f", car.id, cx, cy, tx, ty);
		if (hull) OneBody::Relocate(ref, place, heading);
		else MoveToRef(ref, frame, place.x - frame->position.x, place.y - frame->position.y, place.z - frame->position.z);
	}

	static const char* CheckLoad(const Load& load)
	{
		if (!SameVehicle(load) || Wreck(Reference(load.id)) != load.wreck
			|| (!load.wreck && KitFits::Salvage(load.id) != load.bonus) || BootAccess::Contents(load.id) != load.cargo)
			return "The vehicle or its contents changed. Check the bed again.";
		return VehicleGarage::CrushRefusal(load.id);
	}

	static bool Ready(const Press& press, bool arranging)
	{
		UInt32 generation = s_generation;
		bool any = false;
		for (unsigned i = 0; i < s_loadCount; ++i) {
			Load& load = s_loads[i];
			if (!load.id) continue;
			Car car;
			const char* failure = Standing(press, load, car) ? CheckLoad(load) : "No longer on the bed.";
			if (!failure && !arranging && Trailer::IsHitched(load.id)) failure = "Trailer reattached.";
			if (!failure && load.cargo) {
				auto* player = PlayerCharacter::GetSingleton();
				float x = 0, y = 0;
				if (player) ToPress(press, player->position.x, player->position.y, x, y);
				if (!player || (std::fabs(x) < Policy::kBedHalfWidth + 32 && std::fabs(y) < Policy::kBedHalfLength + 32)) {
					failure = "Stand clear so the boot can be emptied.";
				} else if (!arranging) {
					//releasing a protected captive is irreversible, wait for the unhitched hull to settle
					VehicleRemoval removal(load.id);
					if (!BootAccess::PrepareScrap(Reference(load.id), player)) failure = "The boot could not be emptied safely.";
					if (generation != s_generation) return false;
					if (!failure && !BootAccess::Occupied(load.id)) {
						load.released = load.cargo;
						load.cargo = 0;
					}
				}
				if (!failure && !arranging) failure = Trailer::IsHitched(load.id) ? "Trailer reattached." : CheckLoad(load);
			}
			if (failure) {
				Skip(load.id, failure);
				if (generation != s_generation) return false;
				load.id = 0;
			} else any = true;
		}
		//unhitch only after checking both halves, releasing a trailer wakes its hull
		if (arranging && any) {
			any = false;
			for (unsigned i = 0; i < s_loadCount; ++i) {
				Load& load = s_loads[i];
				if (!load.id) continue;
				if (SameVehicle(load) && Trailer::IsHitched(load.id)) {
					bool detached = Trailer::UncouplePair(load.id, "crusher");
					if (generation != s_generation) return false;
					if (!detached || !SameVehicle(load) || Trailer::IsHitched(load.id)) {
						Skip(load.id, "Could not unhitch safely.");
						if (generation != s_generation) return false;
						load.id = 0;
						continue;
					}
				}
				any = true;
			}
		}
		if (!any) Reset();
		return any;
	}

	static void Arrange(const Press& press)
	{
		if (!Ready(press, true)) return;
		UInt32 generation = s_generation;
		for (unsigned i = 0; i < s_loadCount; ++i) {
			Car car;
			if (!SameVehicle(s_loads[i]) || !Measure(press, s_loads[i].id, car) || Occupied(s_loads[i].id)) continue;
			Seat(press, car);
			//a relocation dispatches through the hull and the scene, the world may have reset under it
			if (generation != s_generation) return;
		}
		ClearBed();
		if (generation != s_generation) return;
		s_phase = Settle;
		s_elapsed = 0;
		s_caughtSaid = false;
		CornerMessage("Stand clear of the crusher.");
		ScrapyardCrusherFx::Warn(Site(press));
	}

	static void Begin(const Press& press)
	{
		if (!Ready(press, false)) return;
		float longest = 0;
		s_roof = 1.0f;
		for (unsigned i = 0; i < s_loadCount; ++i) {
			Car car;
			if (!Standing(press, s_loads[i], car)) {
				s_loads[i].id = 0;
				continue;
			}
			s_loads[i].length = car.length;
			s_loads[i].roof = (std::max)(car.roof, 1.0f);
			s_roof = (std::max)(s_roof, s_loads[i].roof);
			longest = (std::max)(longest, car.length);
		}
		s_scale = Policy::CrushedScale(longest);
		s_bottom = (std::min)(Policy::kCrushedHeight * s_scale, s_roof);
		for (unsigned i = 0; i < s_loadCount; ++i) {
			if (!s_loads[i].id) continue;
			Grip(press, s_loads[i]);
			Log("crusher: lowering on %08X roof %.0f, %u nodes", s_loads[i].id, s_loads[i].roof, s_loads[i].childCount);
		}
		s_phase = Lower;
		s_elapsed = s_crunch = s_peopleWait = 0;
		NiVector3 at = {press.at.x, press.at.y, press.bed + Policy::kHeadRest};
		SoundPlayback::StartCueAt(s_press, kPressDown, 1.0f, at);
		ScrapyardCrusherFx::Lower(Site(press));
		Log("crusher: %u on the bed, head stops at %.0f, crushed scale %.2f", s_loadCount, s_bottom, s_scale);
	}

	//a vehicle driven or dragged off the bed under the head gets its shape back and is left out
	static void Drop(Load& load, const char* reason)
	{
		UInt32 cycle = s_generation;
		Skip(load.id, reason);
		if (cycle != s_generation) return;
		Squash(load, 1.0f);
		if (cycle != s_generation) return;
		load.node = nullptr;
		load.childCount = 0;
		load.id = 0;
	}

	static unsigned PeopleOnBed(const Press& press, UInt32 (&ids)[kMaxPeople])
	{
		unsigned count = 0;
		auto inside = [&](TESObjectREFR* ref) {
			float x, y, z = ref->position.z - press.bed;
			ToPress(press, ref->position.x, ref->position.y, x, y);
			return std::fabs(x) < Policy::kBedHalfWidth && std::fabs(y) < Policy::kBedHalfLength && z > -80 && z < Policy::kHeadRest;
		};
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (player && inside(player)) ids[count++] = player->refID;
		auto tes = TES::GetSingleton();
		auto grid = tes && !tes->currentInterior ? tes->gridCellArray : nullptr;
		if (!grid || !grid->gridCells || !grid->gridSize || grid->gridSize > 15) return count;
		for (auto it = grid->Begin(); (bool)it; ++it) {
			TESObjectCELL* cell = *it;
			if (!cell || !cell->IsAttached()) continue;
			cell->RefLockEnter();
			for (auto refs = cell->objectList.Begin(); (bool)refs && count < kMaxPeople; ++refs) {
				TESObjectREFR* ref = *refs;
				if (ref && ref != player && ref->IsActor() && !ref->IsDeleted() && !ref->GetDisabled() && inside(ref)) ids[count++] = ref->refID;
			}
			cell->RefLockLeave();
		}
		return count;
	}

	static bool Flatten(UInt32 id, const char* where)
	{
		TESObjectREFR* ref = Reference(id);
		if (!ref || !ref->IsActor() || ref->GetDisabled()) return false;
		auto actor = (Actor*)ref;
		if (actor->GetDead() || !actor->baseProcess) return false;
		UInt32 generation = s_generation;
		bool player = actor == PlayerCharacter::GetSingleton();
		actor->DamageHealthAndFatigue(Policy::kCrushDamage, 0, nullptr);
		if (generation != s_generation) return false;
		Log("crusher: %08X caught %s", id, where);
		if (!s_caughtSaid && !player) CornerMessage("Someone was caught in the crusher.");
		s_caughtSaid = true;
		return true;
	}

	//whoever is on the bed or in a vehicle on it takes the head when it reaches them
	static void CrushPeople(const Press& press, float head, float step)
	{
		if ((s_peopleWait -= step) > 0) return;
		s_peopleWait = Policy::kPeopleInterval;
		UInt32 generation = s_generation;
		UInt32 ids[kMaxPeople];
		unsigned count = PeopleOnBed(press, ids);
		for (unsigned i = 0; i < count; ++i) {
			TESObjectREFR* ref = Reference(ids[i]);
			if (!ref) continue;
			bool cargo = false;
			for (unsigned j = 0; j < s_loadCount; ++j)
				if (s_loads[j].released == ids[i] || (s_loads[j].id && s_loads[j].cargo == ids[i])) cargo = true;
			if (cargo || CowboyLasso::InBoot(ids[i])) continue;
			float top = ref->position.z - press.bed + Policy::kPersonHeight;
			UInt32 vehicle = ActorVehicle(ids[i]);
			if (vehicle) {
				unsigned j = 0;
				while (j < s_loadCount && s_loads[j].id != vehicle) ++j;
				if (j < s_loadCount) top = s_loads[j].roof;
				else if (std::find(s_skipped.begin(), s_skipped.end(), vehicle) != s_skipped.end()) continue;
			}
			if (head > top) continue;
			Flatten(ids[i], "under the head");
			//a death dispatches through scripts and the ride, the world may have reset under it
			if (generation != s_generation) return;
		}
		for (unsigned i = 0; i < s_loadCount; ++i) {
			UInt32 vehicle = s_loads[i].id;
			if (!vehicle || head > s_loads[i].roof) continue;
			//passenger slots are one-based and can have gaps
			for (UInt32 seat = 0; seat <= kPassengerCapacity; ++seat) {
				if (!SameVehicle(s_loads[i])) break;
				UInt32 rider = seat ? SeatOccupancy::At(vehicle, seat) : VehicleDriver(vehicle);
				if (!rider) continue;
				Flatten(rider, "in a vehicle");
				if (generation != s_generation) return;
			}
		}
	}

	//any vehicle leaves the world by disable, a spawned one is then deleted and a placed one stays disabled
	static bool Remove(UInt32 id, const char*& failure)
	{
		failure = "The vehicle could not be crushed.";
		auto* load = std::find_if(s_loads.data(), s_loads.data() + s_loadCount, [id](const Load& item) { return item.id == id; });
		if (load == s_loads.data() + s_loadCount) return false;
		UInt32 cycle = s_generation;
		RestoreContact(*load);
		if (cycle != s_generation || CheckLoad(*load) || Occupied(id) || Trailer::IsHitched(id)) return false;
		VehicleRemoval removal(id);
		VehicleReference car(Reference(id));
		UInt32 contents = load->cargo, bonus = load->bonus;
		bool wreck = load->wreck;
		if (!car.Get() || !BootAccess::Store(id)) return false;
		auto current = [&]() {
			return cycle == s_generation && car.Get() && !Occupied(id) && !Trailer::IsHitched(id)
				&& contents == BootAccess::Contents(id) && (wreck || bonus == KitFits::Salvage(id));
		};
		if (current()) ThisCall<void>(kAddr_RefrDisable, car.Get());
		if (current() && car.Get()->GetDisabled() && BootAccess::Scrap(car.Get()) && car.CurrentWorld()) {
			WorldDistribution::Scrap(id);
			OneBody::ForgetHull(id);
			failure = nullptr;
			return true;
		}
		if (car.Get()) BootAccess::CancelScrap(car.Get());
		return false;
	}

	static void Pay(const Policy::Quote& paid, unsigned crushed)
	{
		UInt32 generation = s_generation;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESForm* caps = LookupForm(kCaps);
		if (player && caps && paid.caps > 0) player->AddItem(caps, nullptr, paid.caps);
		if (generation != s_generation) return;
		player = PlayerCharacter::GetSingleton();
		TESForm* scrap = LookupForm(kScrapMetal);
		if (player && scrap && paid.scrap > 0) player->AddItem(scrap, nullptr, paid.scrap);
		if (generation != s_generation) return;
		unsigned total = ScrapyardCrusherTally::Add(crushed);
		char text[160];
		snprintf(text, sizeof(text), "%u %s crushed for %d caps and %d Scrap Metal. %u crushed here so far.",
			crushed, crushed == 1 ? "vehicle" : "vehicles", paid.caps, paid.scrap, total);
		CornerMessage(text);
	}

	static void Finish(const Press& press)
	{
		UInt32 generation = s_generation;
		NiVector3 at = {press.at.x, press.at.y, press.bed + s_bottom};
		Stop(s_hit);
		SoundPlayback::StartCueAt(s_hit, kSlam, 1.0f, at);
		ScrapyardCrusherFx::Bottom(Site(press), s_bottom);
		if (generation != s_generation) return;
		Policy::Quote paid;
		float longest = 0;
		unsigned crushed = 0, refused = 0, count = s_loadCount;
		for (unsigned i = 0; i < count; ++i) {
			UInt32 id = s_loads[i].id;
			Policy::Quote quote = s_loads[i].quote;
			const char* failure = nullptr;
			bool removed = id && GetPlayerVehicle() != id && SameVehicle(s_loads[i]);
			//whoever died in it is set out before it goes
			if (removed && Occupied(id)) {
				StopRideByVehicle(id, false);
				if (generation != s_generation) return;
				SeatOccupancy::ReleaseVehicle(id, true, "crushed");
				if (generation != s_generation) return;
			}
			removed = removed && SameVehicle(s_loads[i]) && !Occupied(id) && (s_loads[i].wreck || s_loads[i].bonus == KitFits::Salvage(id))
				&& Remove(id, failure);
			//removal dispatches through the garage and the hull, the world may have reset under it
			if (generation != s_generation) return;
			if (!removed) {
				Squash(s_loads[i], 1.0f);
				if (!id) continue;
				Log("crusher: %08X not crushed, %s", id, failure ? failure : "it is still in use or changed under the head");
				char text[96];
				snprintf(text, sizeof(text), "The %s could not be crushed.", NameOf(id));
				CornerMessage(text);
				++refused;
				continue;
			}
			KitFits::Forget(id);
			++crushed;
			longest = (std::max)(longest, s_loads[i].length);
			paid.caps += quote.caps;
			paid.scrap += quote.scrap;
			Log("crusher: %08X crushed for %d caps %d scrap", id, quote.caps, quote.scrap);
		}
		Release(false);
		s_loadCount = 0;
		s_from = s_bottom;
		s_phase = Hold;
		s_elapsed = 0;
		if (!crushed) {
			if (!refused) CornerMessage("Nothing was left on the crusher bed.");
			return;
		}
		std::vector<Car> remaining;
		CarsOnBed(press, remaining);
		if (TESObjectREFR* slab = Reference(Own(kCrushed)); slab && remaining.empty()) {
			VehicleReference crushedCar(slab);
			slab->scale = Policy::CrushedScale(longest);
			CdeclCall<void>(0x5AA5D0, slab);
			if (generation == s_generation && crushedCar.Get()) CdeclCall<void>(0x5AA580, slab);
		}
		if (generation == s_generation) Pay(paid, crushed);
	}

	static void Crunch(const Press& press, float head)
	{
		if (head >= s_roof || s_crunch > 0) return;
		s_crunch = Policy::kCrunchInterval;
		char path[260];
		if (!SoundPlayback::PickFromFolder(kCrunches, path)) return;
		NiVector3 at = {press.at.x, press.at.y, press.bed + head};
		Stop(s_hit);
		SoundPlayback::StartCueAt(s_hit, path, 1.0f, at);
		ScrapyardCrusherFx::Crunch(Site(press), head);
	}

	//the crushed car is hauled away shortly after the head is back up
	static void Clear(float dt)
	{
		TESObjectREFR* crushed = Reference(Own(kCrushed));
		if (!crushed || crushed->GetDisabled()) {
			s_unseen = 0;
			return;
		}
		if ((s_unseen += dt) >= Policy::kSlabSeconds) ClearBed();
	}

	UInt32 VehicleOnBed() { return s_phase == Idle ? s_hintVehicle : 0; }

	static void TrackBed()
	{
		UInt32 riding = GetPlayerVehicle(), watched = riding ? riding : s_hintVehicle;
		if (!watched) return;
		TESObjectREFR* ref = Reference(watched);
		Press press;
		Car car;
		bool on = Crushable(ref) && PressFrame(press);
		if (on) {
			float dx = ref->position.x - press.at.x, dy = ref->position.y - press.at.y;
			on = dx * dx + dy * dy < kSearchRange * kSearchRange && Measure(press, watched, car) && Policy::OnBed(car.x, car.y);
		}
		if (!on) {
			s_hintVehicle = 0;
			return;
		}
		if (!riding) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc || pc->parentCell != ref->parentCell
				|| std::hypot(pc->position.x - press.at.x, pc->position.y - press.at.y) > kSearchRange)
				watched = 0;
		}
		s_hintVehicle = watched;
	}

	void Update(float dt)
	{
		if (s_updating || !std::isfinite(dt) || dt < 0) return;
		s_updating = true;

		struct Guard {
			~Guard() { s_updating = false; }
		} guard;

		if (s_phase == Idle) {
			Clear(dt);
			TrackBed();
			return;
		}
		if (s_world != SpawnedActorWorld()) {
			Reset();
			return;
		}
		Press press;
		if (!PressFrame(press)) {
			Reset();
			return;
		}
		if (s_phase == Prompt) {
			if (MessageMenu::Get()) {
				s_elapsed = 0;
				return;
			}
			if (s_button == kPending) {
				s_elapsed += (std::min)(dt, .1f);
				if (s_elapsed < .5f) return;
				CornerMessage("Crusher confirmation lost. Try the controls again.");
			}
			if (s_button != 0) {
				Reset();
				return;
			}
			Arrange(press);
			return;
		}
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1) return;
		float step = dt > 0.1f ? 0.1f : dt;
		s_elapsed += step;
		ScrapyardCrusherFx::Site site = Site(press);
		float strain = 0;
		if (s_phase == Lower) strain = Policy::Strain(Policy::Lowered(s_elapsed, s_bottom), s_roof, s_bottom);
		else if (s_phase == Raise) strain = Policy::kRaiseStrain;
		UInt32 cycle = s_generation;
		ScrapyardCrusherFx::Update(site, step, strain);
		if (cycle != s_generation) return;
		if (s_phase == Settle) {
			if (s_elapsed >= Policy::kSettleSeconds) Begin(press);
			return;
		}
		if (s_phase == Lower) {
			float head = Policy::Lowered(s_elapsed, s_bottom);
			bool any = false;
			for (unsigned i = 0; i < s_loadCount; ++i) {
				Load& load = s_loads[i];
				if (!load.id) continue;
				Car car;
				if (!Standing(press, load, car)) Drop(load, "No longer on the bed.");
				else if ((!load.contacted && head <= load.roof) || s_peopleWait <= step) {
					if (Trailer::IsHitched(load.id)) Drop(load, "Trailer reattached.");
					else if (const char* reason = CheckLoad(load)) Drop(load, reason);
					else if (head <= load.roof) load.contacted = true;
				}
				if (cycle != s_generation) return;
				if (load.id) any = true;
			}
			if (!any) {
				Reset();
				return;
			}
			PlaceHead(head);
			if (cycle != s_generation) return;
			CrushPeople(press, head, step);
			if (cycle != s_generation) return;
			for (unsigned i = 0; i < s_loadCount; ++i) {
				Squash(s_loads[i], Policy::Squash(head, s_loads[i].roof, s_bottom));
				if (cycle != s_generation) return;
			}
			for (unsigned i = 0; i < s_loadCount; ++i) {
				auto& load = s_loads[i];
				if (!load.id || !load.contacted || load.reached || !SameVehicle(load)) continue;
				load.reached = true;
				ScrapyardCrusherFx::Reach(site, Reference(load.id));
				if (cycle != s_generation) return;
			}
			s_crunch -= step;
			Crunch(press, head);
			if (cycle != s_generation) return;
			if (s_elapsed >= Policy::kLowerSeconds) Finish(press);
			return;
		}
		if (s_phase == Hold) {
			if (s_elapsed < Policy::kHoldSeconds) return;
			s_phase = Raise;
			s_elapsed = 0;
			NiVector3 at = {press.at.x, press.at.y, press.bed + s_bottom};
			Stop(s_press);
			SoundPlayback::StartCueAt(s_press, kPressUp, 1.0f, at);
			ScrapyardCrusherFx::Lift(site, s_bottom);
			return;
		}
		PlaceHead(Policy::Raised(s_elapsed, s_from));
		if (s_elapsed >= Policy::kRaiseSeconds) {
			PlaceHead(Policy::kHeadRest);
			ScrapyardCrusherFx::Stop(site.frame.Get());
			s_phase = Idle;
			s_elapsed = 0;
		}
	}
}
