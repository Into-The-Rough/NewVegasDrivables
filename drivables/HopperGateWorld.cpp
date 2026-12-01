#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameExtraData.h"
#include "internal/havok.h"
#include "HopperGateWorld.h"
#include "HopperArrivalQuery.h"
#include "HorseGateTransitPolicy.h"
#include "VehicleProfiles.h"
#include "OneBody.h"
#include "FlightQuery.h"
#include "ReferenceMoveApi.h"
#include "HavokBodyApi.h"
#include "RideNavigationAccess.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "Log.h"
#include <cmath>
#include <cfloat>

namespace Drivables::HopperGateWorld
{
	constexpr float kHullHeadingOffset = 1.57079633f;
	constexpr float kSourceRange = 650.0f;
	constexpr float kArrivalRange = 1024.0f;
	constexpr float kRequestTolerance = 4.0f;
	constexpr float kPositionTolerance = 40.0f;
	constexpr float kDropHeight = 4.0f;
	constexpr float kMinHalfWidth = 36.0f;
	constexpr float kMinHeight = 200.0f;
	constexpr float kMaxHalfWidth = 256.0f;
	constexpr float kMaxHeight = 1024.0f;
	constexpr UInt32 kMaxGridSize = 64;
	constexpr float kRiderHeight = 128.0f;
	constexpr float kPlayerClearance = 60.0f;
	constexpr float kMaxSupportDifference = 24.0f;
	constexpr float kSourceSupportTolerance = 12.0f;
	constexpr UInt32 kDoorFade = 4;
	constexpr unsigned kMaxArrivalCandidates = 45;

	static bool Finite(const NiVector3& point)
	{
		return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
	}

	static float DistanceSquared(const NiVector3& first, const NiVector3& second)
	{
		float x = first.x - second.x, y = first.y - second.y, z = first.z - second.z;
		return x * x + y * y + z * z;
	}

	static bool Near(const NiVector3& first, const NiVector3& second, float radius)
	{
		return Finite(first) && Finite(second) && DistanceSquared(first, second) <= radius * radius;
	}

	static TESObjectREFR* Resolve(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() && !ref->GetDisabled() ? ref : nullptr;
	}

	static TESWorldSpace* OutdoorWorld(TESObjectREFR* ref)
	{
		TESObjectCELL* cell = ref ? ref->parentCell : nullptr;
		return cell && !cell->IsInterior() ? cell->worldSpace : nullptr;
	}

	static UInt32 OutdoorWorldID(TESObjectREFR* ref)
	{
		TESWorldSpace* world = OutdoorWorld(ref);
		return world ? world->refID : 0;
	}

	bool VehicleValid(UInt32 vehicleID)
	{
		TESObjectREFR* vehicle = Resolve(vehicleID);
		if (!vehicle || !OneBody::IsHull(vehicleID) || !vehicle->IsPersistent()
			|| OneBody::Health(vehicleID) <= 0) return false;
		Config* profile = ProfileForForm(OneBody::ProfileFormForHull(vehicleID));
		return profile && profile->hopper && !profile->livingMount;
	}

	static ExtraTeleport::Data* Teleport(TESObjectREFR* door)
	{
		//0x568e50 returns the native extrateleport data, not the extra node
		return door ? ThisCall<ExtraTeleport::Data*>(0x568E50, door) : nullptr;
	}

	static bool Door(TESObjectREFR* door)
	{
		return door && !door->IsDeleted() && !door->GetDisabled() && door->baseForm
			&& door->baseForm->typeID == kFormType_TESObjectDOOR;
	}

	static TESWorldSpace* Destination(ExtraTeleport::Data* teleport)
	{
		if (!teleport || !Door(teleport->linkedDoor)) return nullptr;
		//the native door request at 0x518b70 resolves the linked cell before its world
		TESObjectCELL* cell = ThisCall<TESObjectCELL*>(0x43A2B0, teleport);
		if (cell && cell->IsInterior()) return nullptr;
		return ThisCall<TESWorldSpace*>(0x43A320, teleport);
	}

	static const char* ReadGate(TESObjectREFR* door, UInt32 sourceWorldID, Gate& gate)
	{
		if (!Door(door)) return "not a door";
		if (OutdoorWorldID(door) != sourceWorldID) return "door outside departure world";
		ExtraTeleport::Data* through = Teleport(door);
		TESWorldSpace* destination = Destination(through);
		if (!destination) return "no exterior destination";
		if (through->linkedDoor == door) return "door links to itself";
		if (!Finite(through->position) || !Finite(through->rotation)) return "invalid destination pose";
		//0x586210 is the engine world no-fast-travel predicate, shared with horse gates
		if (ThisCall<bool>(0x586210, destination)) return "destination forbids travel";
		ExtraTeleport::Data* back = Teleport(through->linkedDoor);
		TESWorldSpace* source = Destination(back);
		if (!source || source->refID != sourceWorldID || back->linkedDoor != door
			|| !Finite(back->position)) return "no linked return";
		gate.doorID = door->refID;
		gate.linkedDoorID = through->linkedDoor->refID;
		gate.sourceWorldID = sourceWorldID;
		gate.destinationWorldID = destination->refID;
		gate.destination = through->position;
		return nullptr;
	}

	static bool InReach(TESObjectREFR* vehicle, TESObjectREFR* door, float& distance)
	{
		float dx = door->position.x - vehicle->position.x;
		float dy = door->position.y - vehicle->position.y;
		float dz = door->position.z - vehicle->position.z;
		distance = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (!std::isfinite(distance) || distance > HorseGateTransitPolicy::kGateReach) return false;
		float flat = std::sqrt(dx * dx + dy * dy);
		if (flat < 1.0f) return true;
		float heading = vehicle->rotation.z + kHullHeadingOffset;
		float facing = (dx * std::sin(heading) + dy * std::cos(heading)) / flat;
		return facing >= HorseGateTransitPolicy::kGateFacingCos;
	}

	static void Consider(TESObjectREFR* vehicle, TESObjectREFR* door, UInt32 sourceWorldID,
		Gate& best, float& closest)
	{
		if (!Door(door)) return;
		float distance = 0;
		if (!InReach(vehicle, door, distance) || distance >= closest) return;
		Gate candidate;
		if (const char* why = ReadGate(door, sourceWorldID, candidate)) {
			Log("hopper gate: door %08X at %.0f refused (%s)", door->refID, distance, why);
			return;
		}
		best = candidate;
		closest = distance;
	}

	static void ScanCell(TESObjectREFR* vehicle, TESObjectCELL* cell, UInt32 sourceWorldID,
		Gate& best, float& closest)
	{
		if (!cell || cell->IsInterior() || !cell->IsAttached() || !cell->worldSpace
			|| cell->worldSpace->refID != sourceWorldID) return;
		//sdk reflock uses an unlinked lightcs object; these native methods lock cell+0x80
		ThisCall<void>(0x541AC0, cell);
		for (auto it = cell->objectList.Begin(); (bool)it; ++it)
			Consider(vehicle, it.Get(), sourceWorldID, best, closest);
		ThisCall<void>(0x541AE0, cell);
	}

	static bool CaptureBounds(TESObjectREFR* vehicle, Gate& gate)
	{
		FlightShell::Vec3 low, high;
		if (!FlightQuery::ReadShapeAabb(vehicle, low, high, true)) return false;
		Config* profile = ProfileForForm(OneBody::ProfileFormForHull(vehicle->refID));
		if (!profile || !vehicle->baseForm || !vehicle->baseForm->IsBoundObject()) return false;
		float scale = vehicle->GetScale();
		if (!std::isfinite(scale) || scale <= 0 || !std::isfinite(profile->seatFwdOffset)
			|| !std::isfinite(profile->seatZOffset)) return false;
		const SInt16* bounds = ((TESBoundObject*)vehicle->baseForm)->bounds;
		float hx = fmaxf(fabsf(low.x - vehicle->position.x), fabsf(high.x - vehicle->position.x));
		float hy = fmaxf(fabsf(low.y - vehicle->position.y), fabsf(high.y - vehicle->position.y));
		float bx = fmaxf(fabsf((float)bounds[0]), fabsf((float)bounds[3])) * scale;
		float by = fmaxf(fabsf((float)bounds[1]), fabsf((float)bounds[4])) * scale;
		gate.halfWidth = fmaxf(kMinHalfWidth, fmaxf(std::sqrt(hx * hx + hy * hy),
			std::sqrt(bx * bx + by * by)));
		gate.halfWidth = fmaxf(gate.halfWidth, fabsf(profile->seatFwdOffset) + kMinHalfWidth);
		gate.lift = vehicle->position.z - low.z;
		float top = fmaxf(high.z - low.z, (float)bounds[5] * scale + gate.lift);
		top = fmaxf(top, profile->seatZOffset + gate.lift + kRiderHeight);
		gate.height = fmaxf(kMinHeight, top + kSourceSupportTolerance);
		return std::isfinite(gate.halfWidth) && std::isfinite(gate.height)
			&& std::isfinite(gate.lift) && gate.halfWidth <= kMaxHalfWidth && gate.height <= kMaxHeight;
	}

	bool Find(UInt32 vehicleID, UInt32 crosshairID, Gate& gate)
	{
		Log("hopper gate: try vehicle %08X crosshair %08X", vehicleID, crosshairID);
		if (!VehicleValid(vehicleID)) {
			Log("hopper gate: vehicle is not an available persistent Hopper hull");
			return false;
		}
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* vehicle = Resolve(vehicleID);
		UInt32 sourceWorldID = OutdoorWorldID(player);
		if (!player || player->GetDead() || !vehicle || !sourceWorldID
			|| OutdoorWorldID(vehicle) != sourceWorldID || !Finite(vehicle->position)
			|| !std::isfinite(vehicle->rotation.z)) {
			Log("hopper gate: rider and hull are not ready in the same exterior world");
			return false;
		}
		Gate best;
		float closest = FLT_MAX;
		Consider(vehicle, Resolve(crosshairID), sourceWorldID, best, closest);
		if (!best.doorID) {
			ScanCell(vehicle, player->parentCell, sourceWorldID, best, closest);
			TES* tes = TES::GetSingleton();
			GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
			if (grid && grid->gridCells && grid->gridSize <= kMaxGridSize) {
				UInt32 count = grid->gridSize * grid->gridSize;
				for (UInt32 index = 0; index < count; ++index)
					if (grid->gridCells[index] != player->parentCell)
						ScanCell(vehicle, grid->gridCells[index], sourceWorldID, best, closest);
			}
		}
		if (!best.doorID) {
			Log("hopper gate: no suitable door in reach at %.0f/%.0f/%.0f heading %.2f",
				vehicle->position.x, vehicle->position.y, vehicle->position.z,
				vehicle->rotation.z + kHullHeadingOffset);
			return false;
		}
		if (!CaptureBounds(vehicle, best)) {
			Log("hopper gate: door %08X selected but hull bounds unavailable or invalid", best.doorID);
			return false;
		}
		best.vehicleID = vehicleID;
		best.origin = vehicle->position;
		best.originHeading = vehicle->rotation.z + kHullHeadingOffset;
		gate = best;
		bool eligible = Eligible(gate);
		Log("hopper gate: selected %08X world %08X -> %08X eligible %u", gate.doorID,
			gate.sourceWorldID, gate.destinationWorldID, eligible);
		return eligible;
	}

	bool Eligible(const Gate& gate)
	{
		if (!VehicleValid(gate.vehicleID)) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* vehicle = Resolve(gate.vehicleID);
		TESObjectREFR* door = Resolve(gate.doorID);
		if (!player || player->GetDead() || !vehicle || !door
			|| OutdoorWorldID(player) != gate.sourceWorldID
			|| OutdoorWorldID(vehicle) != gate.sourceWorldID
			|| !Near(vehicle->position, gate.origin, kPositionTolerance)
			|| !Near(player->position, gate.origin, kSourceRange)) return false;
		float distance = 0;
		Gate current;
		return InReach(vehicle, door, distance) && !ReadGate(door, gate.sourceWorldID, current)
			&& current.linkedDoorID == gate.linkedDoorID
			&& current.destinationWorldID == gate.destinationWorldID
			&& Near(current.destination, gate.destination, kRequestTolerance);
	}

	static bool PlayerReady(PlayerCharacter* player)
	{
		return player && player->parentCell && player->parentCell->IsAttached()
			&& player->baseProcess && player->baseProcess->processLevel == 0
			&& player->GetRefNiNode();
	}

	Observation Observe(const Gate& gate)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !VehicleValid(gate.vehicleID)) return Observation::Missing;
		if (player->GetDead()) return Observation::Dead;
		TESObjectREFR* door = Resolve(gate.doorID);
		PositionRequest* request = player->posRequest;
		if (request) {
			//0x518b70 sets cbarg to the actual source door and copies its xtel position
			bool selected = door && request->cbArg == (UInt32)door && !request->fastTravelRef
				&& !request->cell && request->worldSpace
				&& request->worldSpace->refID == gate.destinationWorldID
				&& Near(request->position, gate.destination, kRequestTolerance);
			return selected ? Observation::DoorRequest : Observation::ForeignRequest;
		}
		BaseProcess* process = player->baseProcess;
		HighProcess* high = process && process->processLevel == 0 ? (HighProcess*)process : nullptr;
		//0x8fe960 records fade type 4 and the door pointer; never dereference the saved pointer
		if (high && high->fadeType == kDoorFade)
			return door && high->unk3F0 == (UInt32)door ? Observation::DoorFade : Observation::ForeignRequest;
		if (!PlayerReady(player)) return Observation::Loading;
		UInt32 worldID = OutdoorWorldID(player);
		bool destination = worldID == gate.destinationWorldID && Near(player->position, gate.destination, kArrivalRange);
		bool source = worldID == gate.sourceWorldID && Near(player->position, gate.origin, kSourceRange);
		//strip gates share a worldspace and their broad arrival/departure ranges overlap
		if (source && destination)
			return DistanceSquared(player->position, gate.origin) <= DistanceSquared(player->position, gate.destination)
				? Observation::Source : Observation::Destination;
		if (destination) return Observation::Destination;
		if (source) return Observation::Source;
		return Observation::Elsewhere;
	}

	bool Activate(const Gate& gate)
	{
		if (!Eligible(gate)) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* door = Resolve(gate.doorID);
		if (!PlayerReady(player) || !door || player->posRequest
			|| player->is3rdPerson != player->byte64C) return false;
		//the sdk wrapper preserves native scripts, locks and entry restrictions; callbacks run here
		door->Activate(player, 0, 0, 1);
		return true;
	}

	static bool ClearPath(UInt32 filter, const NiVector3& from, const NiVector3& to)
	{
		float fraction = 1.0f;
		bool complete = false;
		return !SceneQueries::ProbeRay(RideNavigationAccess::RayContext(), { from, to, filter, true },
			{ &fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete }) && complete;
	}

	static bool Support(PlayerCharacter* player, TESObjectREFR* vehicle, UInt32 filter,
		const Gate& gate, NiVector3& ground)
	{
		GroundProbePolicy policy;
		policy.parkedSupport = true;
		policy.ignoreWater = true;
		policy.axleZ = player->position.z + HorseGateTransitPolicy::kStandMaxRise;
		float spread = gate.halfWidth * 0.6f;
		const float offsets[5][2] = { {0, 0}, {spread, spread}, {spread, -spread},
			{-spread, spread}, {-spread, -spread} };
		float lowest = FLT_MAX, highest = -FLT_MAX;
		for (const auto& offset : offsets) {
			NiVector3 sample = { ground.x + offset[0], ground.y + offset[1], ground.z };
			TESObjectCELL* cell = player->parentCell->worldSpace->GetCellAtPos(sample.PS());
			if (!cell || !cell->IsAttached() || cell->IsInterior()
				|| cell->worldSpace != player->parentCell->worldSpace) return false;
			NiVector3 normal = {};
			if (!SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				{ sample, filter, player, vehicle, &policy },
				{ &sample.z, nullptr, nullptr, nullptr, nullptr, &normal })
				|| !Finite(sample) || !Finite(normal)
				|| normal.z < HorseGateTransitPolicy::kMinGroundNormalZ
				|| fabsf(sample.z - player->position.z) > HorseGateTransitPolicy::kStandMaxRise) return false;
			float water = 0;
			if (SceneQueries::ProbeWaterHeight(sample, cell, water)
				&& (!std::isfinite(water) || water > sample.z)) return false;
			lowest = fminf(lowest, sample.z);
			highest = fmaxf(highest, sample.z);
		}
		ground.z = highest;
		return highest - lowest <= kMaxSupportDifference;
	}

	struct ArrivalCandidate
	{
		float forward, side;
	};

	//the original fan ahead of the arriving player first, then beside and behind the door marker
	static unsigned ArrivalCandidates(ArrivalCandidate (&out)[kMaxArrivalCandidates])
	{
		const float forwardSteps[] = { 120, 200, 280, 360, 440 };
		const float sideSteps[] = { 0, 90, -90, 180, -180 };
		const float ringSteps[] = { 120, 200, 280, 360 };
		const float ringAngles[] = { 1.57079633f, -1.57079633f, 2.35619449f, -2.35619449f, 3.14159265f };
		unsigned count = 0;
		for (float forward : forwardSteps)
			for (float side : sideSteps)
				out[count++] = { forward, side };
		for (float radius : ringSteps)
			for (float angle : ringAngles)
				out[count++] = { radius * std::cos(angle), radius * std::sin(angle) };
		return count;
	}

	bool FindArrival(const Gate& gate, bool lastResort, Arrival& arrival)
	{
		arrival = {};
		if (Observe(gate) != Observation::Destination || gate.halfWidth < kMinHalfWidth
			|| gate.height < kMinHeight || !std::isfinite(gate.halfWidth)
			|| !std::isfinite(gate.height) || !std::isfinite(gate.lift)
			|| gate.halfWidth > kMaxHalfWidth || gate.height > kMaxHeight) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* vehicle = Resolve(gate.vehicleID);
		if (!player || !vehicle || !std::isfinite(player->rotation.z)) return false;
		float heading = player->rotation.z;
		float fx = std::sin(heading), fy = std::cos(heading);
		UInt32 filter = VehicleFilterInfo(player, LAYER_CAMERAPICK);
		float separation = gate.halfWidth + kPlayerClearance;
		float hullClearance = gate.height - kRiderHeight;
		ArrivalCandidate candidates[kMaxArrivalCandidates];
		unsigned total = ArrivalCandidates(candidates);
		char codes[kMaxArrivalCandidates + 1] = {};
		unsigned range = 0, ground = 0, path = 0, volume = 0, hull = 0;
		Arrival found[4];
		for (unsigned index = 0; index < total; ++index) {
			const ArrivalCandidate& candidate = candidates[index];
			char& code = codes[index];
			code = '.';
			if (candidate.forward * candidate.forward + candidate.side * candidate.side
				< separation * separation) continue;
			NiVector3 point = { player->position.x + fx * candidate.forward + fy * candidate.side,
				player->position.y + fy * candidate.forward - fx * candidate.side, player->position.z };
			if (!Near(point, gate.destination, kArrivalRange)) { code = 'R'; ++range; continue; }
			if (!Support(player, vehicle, filter, gate, point)) { code = 'G'; ++ground; continue; }
			bool open = ClearPath(filter, { player->position.x, player->position.y, player->position.z + 70.0f },
				{ point.x, point.y, point.z + 70.0f });
			ArrivalFit fit = ArrivalFit::Support;
			if (!open) { code = 'P'; ++path; }
			else if (HopperArrivalQuery::Clear(point, gate.halfWidth, gate.height, gate.vehicleID)) {
				code = 'C';
				fit = ArrivalFit::Clear;
			}
			else if (HopperArrivalQuery::Clear(point, gate.halfWidth, hullClearance, gate.vehicleID)) {
				code = 'H'; ++hull;
				fit = ArrivalFit::Hull;
			}
			else { code = 'V'; ++volume; }
			//a support fit with an open path outranks one behind a wall
			unsigned slot = open ? unsigned(fit) - 1 : 3;
			if (found[slot].fit != ArrivalFit::None) continue;
			found[slot] = { { point.x, point.y, point.z + gate.lift + kDropHeight }, heading,
				fit == ArrivalFit::Clear ? gate.height : fit == ArrivalFit::Hull ? hullClearance : 0, fit };
			if (fit == ArrivalFit::Clear) break;
		}
		unsigned usable = lastResort ? 4 : 2;
		for (unsigned slot = 0; slot < usable && arrival.fit == ArrivalFit::None; ++slot)
			arrival = found[slot];
		static const char* const names[] = { "none", "clear", "hull", "support" };
		if (arrival.fit == ArrivalFit::None) {
			Log("hopper gate: arrival search%s found no fit, range %u ground %u path %u volume %u hull-only %u [%s]",
				lastResort ? " (last resort)" : "", range, ground, path, volume, hull, codes);
			return false;
		}
		if (arrival.fit != ArrivalFit::Clear)
			Log("hopper gate: arrival search%s settled for %s fit, range %u ground %u path %u volume %u hull-only %u [%s]",
				lastResort ? " (last resort)" : "", names[unsigned(arrival.fit)], range, ground, path, volume, hull, codes);
		Log("hopper gate: arrival at %.0f/%.0f/%.0f width %.1f height %.1f lift %.1f fit %s",
			arrival.position.x, arrival.position.y, arrival.position.z, gate.halfWidth, arrival.clearance,
			gate.lift, names[unsigned(arrival.fit)]);
		return true;
	}

	bool Move(const Gate& gate, const NiVector3& position, float heading, bool returning)
	{
		if (!VehicleValid(gate.vehicleID) || !Finite(position) || !std::isfinite(heading)) return false;
		TESObjectREFR* vehicle = Resolve(gate.vehicleID);
		TESObjectREFR* target = returning ? Resolve(gate.doorID) : PlayerCharacter::GetSingleton();
		UInt32 worldID = returning ? gate.sourceWorldID : gate.destinationWorldID;
		if (!vehicle || !target) return false;
		//sdk getparentworld is unlinked; native lookup also resolves an unloaded persistent anchor
		TESWorldSpace* targetWorld = returning ? ThisCall<TESWorldSpace*>(0x575D70, target) : OutdoorWorld(target);
		if (!targetWorld || targetWorld->refID != worldID
			|| (!returning && Observe(gate) != Observation::Destination)) return false;
		//moveto refiles the same persistent hull; callbacks can reset the caller's transit generation
		MoveToRef(vehicle, target, position.x - target->position.x,
			position.y - target->position.y, position.z - target->position.z);
		return true;
	}

	bool Ready(const Gate& gate, const NiVector3& position, bool returning)
	{
		if (!VehicleValid(gate.vehicleID)) return false;
		TESObjectREFR* vehicle = Resolve(gate.vehicleID);
		UInt32 worldID = returning ? gate.sourceWorldID : gate.destinationWorldID;
		return vehicle && OutdoorWorldID(vehicle) == worldID && vehicle->parentCell->IsAttached()
			&& Near(vehicle->position, position, kPositionTolerance)
			&& vehicle->GetRefNiNode() && OneBody::ReadyForDrive(gate.vehicleID);
	}

	bool Place(const Gate& gate, const NiVector3& position, float heading, bool returning, float clearance)
	{
		if (!std::isfinite(heading) || !Ready(gate, position, returning)) return false;
		Observation observation = Observe(gate);
		if (observation != (returning ? Observation::Source : Observation::Destination)) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* vehicle = Resolve(gate.vehicleID);
		if (!player || !vehicle) return false;
		NiVector3 ground = { position.x, position.y, position.z - gate.lift - (returning ? 0.0f : kDropHeight) };
		float expectedGround = ground.z;
		float tolerance = returning ? kSourceSupportTolerance : kDropHeight;
		if (!Support(player, vehicle, VehicleFilterInfo(player, LAYER_CAMERAPICK), gate, ground)
			|| fabsf(ground.z - expectedGround) > tolerance
			|| (clearance > 0 && !HopperArrivalQuery::Clear(ground, gate.halfWidth, clearance, gate.vehicleID))) return false;
		//the onebody primitive applies canonical heading and clears both body velocities
		return OneBody::Relocate(vehicle, position, heading);
	}

	bool Orient(const Gate& gate, float heading)
	{
		if (!VehicleValid(gate.vehicleID) || !std::isfinite(heading)) return false;
		TESObjectREFR* vehicle = Resolve(gate.vehicleID);
		if (!vehicle) return false;
		//0x575700 marks the reference rotation modified even while its 3d is unloaded
		SetAngleZ(vehicle, 0, 0, heading - kHullHeadingOffset);
		return true;
	}
}
