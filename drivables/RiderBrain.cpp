#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/GameExtraData.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include "drivables/CoreState.h"
#include "drivables/OneBody.h"
#include "drivables/RideApi.h"
#include "drivables/RiderBrain.h"
#include "RiderJourneys.h"
#include "RiderWhistle.h"
#include "drivables/MountedTravellers.h"
#include "drivables/RiderPackageRefs.h"
#include "drivables/RiderWalks.h"
#include "drivables/RideReadiness.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/VehicleAccess.h"

namespace Drivables
{
	namespace RiderBrain
	{
		constexpr float kTick = 2.0f;
		constexpr float kRemountReach = 1500.0f;
		constexpr float kBoardReach = 150.0f; //units from its ride a rider gets on, further off it walks there first
		constexpr float kRemountCooldown = 8.0f;
		constexpr float kForgetDistance = 6000.0f;
		constexpr UInt32 kMaxParked = 16;
		//rides or riders read off the leftover books in one look
		constexpr UInt32 kMaxListed = 128;
		constexpr UInt32 kMaxResidents = 32;
		constexpr UInt32 kScriptAssignedPackage = 0x4000;

		//an unseated rider, thrown or forced off to fight, never chose to step off and remounts whatever its package wants
		struct Parked {
			UInt32 npcID;
			UInt32 vehID;
			float cooldown;
			bool unseated;
		};
		static Parked s_parked[kMaxParked];
		static UInt32 s_parkedCount = 0;
		static float s_tick = 0;
		static bool s_residentsResolved = false;
		static bool s_residentsLogged = false;
		static UInt32 s_residentListID = 0;

		const char* ModeName(Mode mode)
		{
			switch (mode) {
			case kWander: return "wander";
			case kTravel: return "travel";
			case kFollow: return "follow";
			case kPatrol: return "patrol";
			case kHunt: return "hunt";
			case kDismount: return "dismount";
			default: return "none";
			}
		}

		static TESObjectREFR* AsRef(TESForm* form)
		{
			return form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
				? (TESObjectREFR*)form : nullptr;
		}

		//0x675DE0 = TESPackage::GetLocationCoord, thiscall returning NiPoint3 through a
		//hidden first argument, then the actor the package runs on
		static bool PackagePoint(TESPackage* package, Actor* actor, NiVector3* out)
		{
			NiVector3 point = {};
			((NiVector3*(__thiscall*)(TESPackage*, NiVector3*, Actor*))0x675DE0)(
				package, &point, actor);
			if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
				return false;
			float dx = point.x - actor->position.x, dy = point.y - actor->position.y;
			if (dx * dx + dy * dy > 300000.0f * 300000.0f) return false;
			*out = point;
			return true;
		}

		//a patrol walks the marker's linked chain, the markers link to each other
		static UInt32 PatrolRoute(TESObjectREFR* first, NiVector3* out, UInt32 max)
		{
			UInt32 count = 0;
			TESObjectREFR* marker = first;
			while (marker && count < max) {
				for (UInt32 i = 0; i < count; i++)
					if (out[i].x == marker->position.x && out[i].y == marker->position.y)
						return count;
				out[count++] = marker->position;
				marker = RiderPackageRefs::Linked(marker);
			}
			return count;
		}

		bool Fighting(Actor* rider)
		{
			return rider && rider->isInCombat;
		}

		bool Decide(Actor* driver, TESObjectREFR* vehicle, bool exposedRide, Intent& out, bool traffic,
			UInt32 huntTargetID, float chaseLeash)
		{
			out = Intent();
			if (!driver || !vehicle || driver->IsDeleted() || driver->GetDisabled()
				|| !driver->baseProcess) return false;
			Actor* combatTarget = Fighting(driver) ? driver->GetCombatTarget() : nullptr;
			if (combatTarget && chaseLeash > 0) {
				float dx = combatTarget->position.x - vehicle->position.x;
				float dy = combatTarget->position.y - vehicle->position.y;
				if (dx * dx + dy * dy > chaseLeash * chaseLeash) combatTarget = nullptr;
			}
			bool fleeing = traffic && Traffic::UnderFireResponse(vehicle->refID) == UnderFire::kFlee;
			if (combatTarget && combatTarget->parentCell && !combatTarget->GetDead()
				&& !fleeing && (!traffic || exposedRide || Traffic::HuntsFights(vehicle->refID))) {
				out.mode = exposedRide ? kDismount : kHunt;
				out.targetRefID = combatTarget->refID;
				out.why = "combat";
				return true;
			}
			if (huntTargetID && !fleeing) {
				TESForm* hf = LookupForm(huntTargetID);
				TESObjectREFR* hunt = hf && (hf->IsActor() || hf->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)hf : nullptr;
				if (hunt && hunt->parentCell && !(hunt->IsActor() && ((Actor*)hunt)->GetDead())) {
					out.mode = kHunt;
					out.targetRefID = huntTargetID;
					out.why = "standing target";
					return true;
				}
			}
			//a population's ride travels to its destination and parks at the edge of the town round it
			RideDestinations::Destination destination;
			if (traffic && Traffic::DestinationOf(vehicle->refID, &destination)) {
				bool arrived = RideDestinations::Arrived(destination, vehicle->position.x, vehicle->position.y);
				out.mode = arrived ? kDismount : kTravel;
				out.arrived = arrived;
				out.point = NiVector3(destination.x, destination.y, destination.z);
				out.radius = destination.radius;
				out.targetRefID = destination.refID;
				out.why = arrived ? "destination reached" : "standing destination";
				return true;
			}
			TESPackage* package = driver->baseProcess->GetCurrentPackage();
			if (traffic && package && !(package->packageFlags & kScriptAssignedPackage)
				&& (package->type == TESPackage::kPackageType_Follow
					|| package->type == TESPackage::kPackageType_InGameDialogue
					|| package->type == TESPackage::kPackageType_MovementBlocked)
				&& package == driver->baseProcess->GetInterruptPackage())
				package = driver->baseProcess->GetStablePackage();
			if (!package) {
				out.mode = kWander;
				out.why = "no package";
				return true;
			}
			out.packageType = (UInt8)package->type;
			//a package pinned to wherever the actor is now means roam here, our wander
			bool hereabouts = package->location && package->location->locationType
				== TESPackage::LocationData::kPackLocation_CurrentLocation;
			if (hereabouts) {
				out.mode = kWander;
				out.why = "current location package";
				return true;
			}
			TESObjectREFR* locationRef = RiderPackageRefs::Location(package, driver);
			if (locationRef && locationRef->parentCell && locationRef->parentCell->IsInterior()) {
				out.mode = kDismount;
				out.arrived = true;
				out.why = "interior destination";
				return true;
			}
			switch (package->type) {
			case TESPackage::kPackageType_Travel:
			case TESPackage::kPackageType_Guard:
			case TESPackage::kPackageType_Ambush:
			case TESPackage::kPackageType_Find:
				if (!PackagePoint(package, driver, &out.point)) {
					out.mode = kWander;
					out.why = "no location";
					return true;
				}
				out.mode = kTravel;
				out.radius = package->location ? (float)package->location->radius : 0;
				out.why = "travel package";
				return true;
			case TESPackage::kPackageType_Patrol:
				out.routeCount = PatrolRoute(locationRef, out.route, kMaxRoute);
				if (out.routeCount >= 2) {
					out.mode = kPatrol;
					out.why = "patrol chain";
					return true;
				}
				if (PackagePoint(package, driver, &out.point)) {
					out.mode = kTravel;
					out.radius = package->location ? (float)package->location->radius : 0;
					out.why = "patrol point";
					return true;
				}
				out.mode = kWander;
				out.why = "patrol without markers";
				return true;
			case TESPackage::kPackageType_Follow:
			case TESPackage::kPackageType_Escort:
			case TESPackage::kPackageType_Accompany:
				if (TESObjectREFR* target = RiderPackageRefs::Target(package, driver)) {
					if (target->parentCell && !target->parentCell->IsInterior()) {
						out.mode = kFollow;
						out.targetRefID = target->refID;
						out.why = "follow package";
						return true;
					}
					out.mode = kDismount;
					out.arrived = true;
					out.why = "follow target indoors";
					return true;
				}
				out.mode = kWander;
				out.why = "follow without target";
				return true;
			//engine chatter (InGameDialogue) is not a reason to get off, an authored
			//Dialogue package is
			case TESPackage::kPackageType_Sleep:
			case TESPackage::kPackageType_Eat:
			case TESPackage::kPackageType_UseItemAt:
			case TESPackage::kPackageType_Activate:
			case TESPackage::kPackageType_Dialogue:
				out.mode = kDismount;
				out.arrived = true;
				out.why = "package needs legs";
				return true;
			default:
				out.mode = kWander;
				out.why = "wander";
				return true;
			}
		}

		void NoteParked(UInt32 npcRefID, UInt32 vehRefID)
		{
			if (!npcRefID || !vehRefID) return;
			for (UInt32 i = 0; i < s_parkedCount; i++)
				if (s_parked[i].npcID == npcRefID) {
					s_parked[i].vehID = vehRefID;
					s_parked[i].cooldown = kRemountCooldown;
					s_parked[i].unseated = false;
					return;
				}
			if (s_parkedCount >= kMaxParked) {
				for (UInt32 i = 1; i < kMaxParked; i++) s_parked[i - 1] = s_parked[i];
				s_parkedCount = kMaxParked - 1;
			}
			s_parked[s_parkedCount++] = {npcRefID, vehRefID, kRemountCooldown, false};
			Log("brain: rider %08X parked %08X, remount watched", npcRefID, vehRefID);
		}

		void NoteUnseated(UInt32 npcRefID, UInt32 vehRefID)
		{
			NoteParked(npcRefID, vehRefID);
			for (UInt32 i = 0; i < s_parkedCount; i++)
				if (s_parked[i].npcID == npcRefID && npcRefID) s_parked[i].unseated = true;
		}

		bool ParkedVehicle(UInt32 vehRefID)
		{
			for (UInt32 i = 0; i < s_parkedCount; i++)
				if (vehRefID && s_parked[i].vehID == vehRefID) return true;
			return false;
		}

		bool IsParked(UInt32 npcRefID, UInt32 vehRefID)
		{
			for (UInt32 i = 0; i < s_parkedCount; i++)
				if (s_parked[i].npcID == npcRefID) return npcRefID && s_parked[i].vehID == vehRefID;
			return false;
		}

		void ForgetParked(UInt32 npcRefID)
		{
			for (UInt32 i = 0; i < s_parkedCount; i++)
				if (npcRefID && s_parked[i].npcID == npcRefID) {
					s_parked[i] = s_parked[--s_parkedCount];
					Log("brain: parked rider %08X released", npcRefID);
					return;
				}
		}

		void ForgetVehicle(UInt32 vehRefID)
		{
			for (UInt32 i = 0; i < s_parkedCount;) {
				if (!vehRefID || s_parked[i].vehID != vehRefID) { i++; continue; }
				Log("brain: parked rider %08X lets %08X go", s_parked[i].npcID, vehRefID);
				s_parked[i] = s_parked[--s_parkedCount];
			}
		}

		//a pair bound for a destination rides until it reaches it, else a package wants a ride when its
		//destination, less the radius it is content within, lies beyond walking reach
		static bool WantsToRide(Actor* npc, TESObjectREFR* veh)
		{
			if (!npc->baseProcess || Fighting(npc) || npc->GetSitSleepState()) return false;
			RideDestinations::Destination destination;
			if (Traffic::DestinationOf(veh->refID, &destination))
				return !RideDestinations::Arrived(destination, veh->position.x, veh->position.y);
			TESPackage* package = npc->baseProcess->GetCurrentPackage();
			if (!package) return false;
			switch (package->type) {
				case TESPackage::kPackageType_Sleep:
				case TESPackage::kPackageType_Eat:
				case TESPackage::kPackageType_UseItemAt:
				case TESPackage::kPackageType_Activate:
				case TESPackage::kPackageType_Dialogue:
					return false;
				default:
					break;
			}
			TESPackage::LocationData* location = package->location;
			if (location && location->locationType
				== TESPackage::LocationData::kPackLocation_NearReference) {
				TESObjectREFR* ref = AsRef(location->object.form);
				if (ref && ref->parentCell && ref->parentCell->IsInterior()) return false;
			}
			if (location && location->locationType == TESPackage::LocationData::kPackLocation_CurrentLocation)
				return false;
			NiVector3 goal = {};
			float radius = 0;
			bool have = false;
			if (package->type == TESPackage::kPackageType_Follow || package->type == TESPackage::kPackageType_Escort
				|| package->type == TESPackage::kPackageType_Accompany) {
				TESObjectREFR* target = RiderPackageRefs::Target(package, npc);
				if (target && target->parentCell && !target->parentCell->IsInterior()) {
					goal = target->position;
					have = true;
				}
			} else {
				have = PackagePoint(package, npc, &goal);
				radius = location ? (float)location->radius : 0;
			}
			if (!have) return false;
			float dx = goal.x - npc->position.x, dy = goal.y - npc->position.y;
			float reach = sqrtf(dx * dx + dy * dy) - (radius > 0 ? radius : 0);
			return reach > kRemountReach;
		}

		static bool TryMount(Actor* npc, TESObjectREFR* veh, const char* who, float reach, bool unseated = false)
		{
			if (RiderJourneys::Owns(veh->refID)) return false;
			if (MountedTravellers::OwnsPair(npc->refID, veh->refID)) return false;
			if (!VehicleAccess::NpcMayUse(veh, npc)) return false;
			if (!npc->parentCell || npc->IsDeleted() || npc->GetDisabled()
				|| npc->GetDead() || !npc->GetRefNiNode()) return false;
			if (!veh->parentCell || !veh->GetRefNiNode()) return false;
			if (RideStateForVehicle(veh->refID) != kState_None) return false;
			if (RideVehicleForDriver(npc->refID)) return false;
			float dx = veh->position.x - npc->position.x, dy = veh->position.y - npc->position.y;
			if (dx * dx + dy * dy > reach * reach) return false;
			if (unseated ? npc->baseProcess && npc->baseProcess->GetKnockedState() : !WantsToRide(npc, veh)) return false;
			//a rider off at a distance walks to its ride, the ride starts from beside it
			if (dx * dx + dy * dy > kBoardReach * kBoardReach) {
				if (npc->baseForm)
					RiderWalks::Start(npc->refID, npc->baseForm->refID, veh->refID, veh->position.x, veh->position.y, kBoardReach * .5f, true);
				return false;
			}
			RiderWalks::Stop(npc->refID);
			RideRequest request;
			request.vehicle = veh;
			request.driver = npc;
			request.navMode = kNav_Wander;
			request.source = kRide_Script;
			Traffic::AdoptRemount(request);
			const char* error = nullptr;
			if (!StartRide(request, &error)) {
				Log("brain: %s %08X could not mount %08X (%s)", who, npc->refID, veh->refID,
					error ? error : "unknown");
				return false;
			}
			Log("brain: %s %08X mounts %08X%s", who, npc->refID, veh->refID,
				request.source == kRide_Traffic ? " as traffic" : "");
			return true;
		}

		static void ResolveResidents()
		{
			if (s_residentsResolved) return;
			s_residentsResolved = true;
			//0x483A00 = console editor-id lookup
			TESForm* form = ((TESForm*(__cdecl*)(const char*))0x483A00)("DrvRiders");
			if (form && form->typeID == kFormType_BGSListForm) {
				s_residentListID = form->refID;
				Log("brain: DrvRiders list found");
			}
		}

		//placed riders: an npc ref in DrvRiders linked to its vehicle ref mounts it
		//whenever its package wants to move and both are loaded
		static void UpdateResidents()
		{
			if (!s_residentListID) return;
			TESForm* form = LookupForm(s_residentListID);
			if (!form || form->typeID != kFormType_BGSListForm) return;
			BGSListForm* list = (BGSListForm*)form;
			UInt32 seen = 0, linked = 0;
			for (auto node = list->list.Head(); node && seen < kMaxResidents; node = node->next) {
				TESObjectREFR* ref = AsRef(node->data);
				if (!ref || !ref->IsActor()) continue;
				seen++;
				Actor* npc = (Actor*)ref;
				TESObjectREFR* veh = RiderPackageRefs::Linked(ref);
				if (veh) linked++;
				if (!veh || veh->IsActor() && veh == ref) continue;
				bool parkedElsewhere = false;
				for (UInt32 i = 0; i < s_parkedCount; i++)
					if (s_parked[i].npcID == npc->refID) parkedElsewhere = true;
				if (parkedElsewhere) continue;
				TryMount(npc, veh, "resident", kRemountReach);
			}
			if (!s_residentsLogged) {
				s_residentsLogged = true;
				Log("brain: resident links checked %u found %u", seen, linked);
			}
		}

		//a dead horse, a wrecked hull, a ref deleted or disabled, or a ride the player took is never remounted
		static bool Rideable(TESObjectREFR* veh)
		{
			if (!veh->parentCell || veh->IsDeleted() || veh->GetDisabled() || !AiVehicleAlive(veh)
				|| VehicleAccess::IsRetained(veh->refID)) return false;
			float floor = Traffic::RemountFloor(veh->refID);
			if (floor > 0 && OneBody::IsHull(veh->refID)
				&& OneBody::Health(veh->refID) < OneBody::MaxHealth(veh->refID) * floor) return false;
			return true;
		}

		static bool Within(TESObjectREFR* a, TESObjectREFR* b, float reach)
		{
			float dx = a->position.x - b->position.x, dy = a->position.y - b->position.y;
			return dx * dx + dy * dy <= reach * reach;
		}

		static Actor* OnFoot(UInt32 id)
		{
			TESObjectREFR* ref = id ? AsRef(LookupForm(id)) : nullptr;
			Actor* npc = ref && ref->IsActor() ? (Actor*)ref : nullptr;
			return npc && npc->parentCell && !npc->IsDeleted() && !npc->GetDisabled() && !npc->GetDead()
					&& !RideVehicleForDriver(id)
				? npc
				: nullptr;
		}

		//the nearest ride left on the road that nobody is coming back for and the rider may use, never taken from a
		//rider who still stands within reach of it
		static TESObjectREFR* FreeRide(Actor* npc, UInt32 except)
		{
			UInt32 rides[kMaxListed], partners[kMaxListed];
			UInt32 count = TrafficLeftovers::List(true, rides, partners, kMaxListed);
			TESObjectREFR* best = nullptr;
			float nearest = kRemountReach * kRemountReach;
			for (UInt32 i = 0; i < count; i++) {
				TESObjectREFR* veh = rides[i] != except ? AsRef(LookupForm(rides[i])) : nullptr;
				if (!veh || !Rideable(veh) || RideStateForVehicle(rides[i]) != kState_None || ParkedVehicle(rides[i])
					|| RiderJourneys::Owns(rides[i]) || !VehicleAccess::NpcMayUse(veh, npc)) continue;
				//a rider on foot gets on a ride it sits astride, never into a cab
				Config* profile = IsLivingMountActor(veh) ? nullptr : ProfileForVehicle(veh);
				if (!IsLivingMountActor(veh) && !(profile && HasExposedRider(*profile))) continue;
				Actor* owner = partners[i] != npc->refID ? OnFoot(partners[i]) : nullptr;
				if (owner && Within(owner, veh, kRemountReach)) continue;
				float dx = veh->position.x - npc->position.x, dy = veh->position.y - npc->position.y;
				if (dx * dx + dy * dy > nearest) continue;
				nearest = dx * dx + dy * dy;
				best = veh;
			}
			return best;
		}

		//a rider the books still hold who stands on foot with nobody watching it goes back to its own ride, or with that
		//gone to the nearest one free
		static void AdoptOnFoot()
		{
			UInt32 riders[kMaxListed], partners[kMaxListed];
			UInt32 count = TrafficLeftovers::List(false, riders, partners, kMaxListed);
			for (UInt32 i = 0; i < count; i++) {
				bool watched = false;
				for (UInt32 p = 0; p < s_parkedCount; p++)
					if (s_parked[p].npcID == riders[i]) watched = true;
				Actor* npc = watched || RiderJourneys::RideOf(riders[i]) ? nullptr : OnFoot(riders[i]);
				if (!npc || MountedTravellers::OwnsPair(riders[i], partners[i])) continue;
				TESObjectREFR* own = partners[i] ? AsRef(LookupForm(partners[i])) : nullptr;
				bool keeps = own && Rideable(own) && Within(own, npc, kRemountReach) && VehicleAccess::NpcMayUse(own, npc)
					&& RideStateForVehicle(own->refID) == kState_None && !ParkedVehicle(own->refID);
				TESObjectREFR* ride = keeps ? own : FreeRide(npc, 0);
				if (!ride) continue;
				Log("brain: rider %08X on foot goes for %08X, %s", riders[i], ride->refID, keeps ? "its own ride" : "a ride left on the road");
				NoteUnseated(riders[i], ride->refID);
			}
		}

		static void UpdateParked()
		{
			for (UInt32 i = 0; i < s_parkedCount;) {
				Parked& entry = s_parked[i];
				TESObjectREFR* npcRef = AsRef(LookupForm(entry.npcID));
				TESObjectREFR* veh = AsRef(LookupForm(entry.vehID));
				Actor* npc = npcRef && npcRef->IsActor() ? (Actor*)npcRef : nullptr;
				bool gone = !npc || npc->IsDeleted() || npc->GetDisabled() || npc->GetDead() || !npc->parentCell;
				bool drop = gone || !veh || !Rideable(veh);
				if (!drop) {
					float dx = veh->position.x - npc->position.x;
					float dy = veh->position.y - npc->position.y;
					if (dx * dx + dy * dy > kForgetDistance * kForgetDistance) drop = true;
				}
				//with its own ride gone a rider takes the nearest one left free, on the terms it had for its own
				if (TESObjectREFR* other = drop && !gone ? FreeRide(npc, entry.vehID) : nullptr) {
					Log("brain: rider %08X, its ride %08X gone, goes for %08X left on the road", entry.npcID, entry.vehID, other->refID);
					entry.vehID = other->refID;
					entry.cooldown = kRemountCooldown;
					i++;
					continue;
				}
				if (drop) {
					Log("brain: parked rider %08X forgotten", entry.npcID);
					s_parked[i] = s_parked[--s_parkedCount];
					continue;
				}
				//a rider still fighting tries the first tick its fight is over, nobody rides off while the player is in a conversation
				entry.cooldown = Fighting(npc) ? 0 : MENU_VISIBILITY[kMenuType_Dialog] ? kRemountCooldown
																					   : entry.cooldown - kTick;
				if (entry.cooldown <= 0 && !Fighting(npc)) {
					entry.cooldown = kRemountCooldown;
					if (TryMount(npc, veh, entry.unseated ? "unseated rider" : "parked rider", kForgetDistance, entry.unseated)) {
						s_parked[i] = s_parked[--s_parkedCount];
						continue;
					}
					//a rider walking to its ride looks again as soon as the brain ticks
					float dx = veh->position.x - npc->position.x, dy = veh->position.y - npc->position.y;
					float reach = dx * dx + dy * dy;
					if (reach > kBoardReach * kBoardReach) {
						entry.cooldown = kTick;
						RiderWhistle::Call(entry.npcID, entry.vehID);
					}
				}
				i++;
			}
		}

		void Init()
		{
			s_parkedCount = 0;
			s_residentsResolved = false;
			s_residentsLogged = false;
			s_residentListID = 0;
			s_tick = kTick;
		}

		void OnWorldReset()
		{
			s_parkedCount = 0;
			s_residentsLogged = false;
		}

		void Update(float dt)
		{
			if (!std::isfinite(dt) || dt < 0) dt = 0;
			s_tick -= dt;
			if (s_tick > 0) return;
			s_tick = kTick;
			ResolveResidents();
			UpdateParked();
			AdoptOnFoot();
			UpdateResidents();
		}
	}
}
