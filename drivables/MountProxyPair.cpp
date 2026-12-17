#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "MountProxyPair.h"
#include "MountPairRegistry.h"
#include "HorseWalkingCollision.h"
#include "RaceActorCollision.h"
#include "Log.h"

namespace Drivables { UInt8* GetCharCtrl(Actor* actor); }

namespace Drivables::MountProxyPair
{
	constexpr unsigned kCharacterLayer = 30;
	constexpr unsigned kLayerMask = 0x7F;
	constexpr unsigned kPhantom = 2;
	constexpr unsigned kLogFrames = 120;
	constexpr unsigned kCollectorTypes = 2;
	constexpr unsigned kRefusalLogs = 16;
	static Registry s_pairs;
	static Registry s_vehicles, s_hulls;
	static std::atomic<bool> s_active{false};
	static std::atomic<unsigned> s_contacts{0};
	static bool s_ready = false;
	static unsigned s_refusals = 0;
	using AddPoint = void(__thiscall*)(void*, const hkpCdPoint*);
	using AddRootPoint = void(__thiscall*)(void*, const hkCdPoint*);
	static AddPoint s_addPoint[kCollectorTypes];
	static AddRootPoint s_addRootPoint[kCollectorTypes];

	static bool Ignore(const hkCdBody* a, const hkCdBody* b)
	{
		if (RaceActorCollision::IgnorePair(a, b)) return true;
		unsigned approach = HorseWalkingCollision::ApproachHorse();
		if ((!approach && !s_active.load(std::memory_order_acquire)) || !a || !b) return false;
		const auto* first = (const hkpCollidableHeader*)a->GetRoot();
		const auto* second = (const hkpCollidableHeader*)b->GetRoot();
		bool firstCharacter = first->collisionType == kPhantom
			&& (first->filterInfo & kLayerMask) == kCharacterLayer;
		bool secondCharacter = second->collisionType == kPhantom
			&& (second->filterInfo & kLayerMask) == kCharacterLayer;
		if (!firstCharacter && !secondCharacter) return false;
		if (HorseWalkingCollision::IgnoreMountedPair(first, second)) return true;
		const auto* character = firstCharacter ? first : second;
		const auto* other = firstCharacter ? second : first;
		TESObjectREFR* ref = character->GetParentRef();
		unsigned firstID = ref ? ref->refID : 0;
		unsigned vehicle = s_vehicles.HorseForRider(firstID);
		if (!vehicle && !(firstCharacter && secondCharacter)) return false;
		ref = other->GetParentRef();
		unsigned secondID = ref ? ref->refID : 0;
		constexpr unsigned kPlayerRefID = 0x14;
		if (approach && firstCharacter && secondCharacter && ((firstID == kPlayerRefID && secondID == approach) || (secondID == kPlayerRefID && firstID == approach))) return true;
		bool horsePair = firstCharacter && secondCharacter && firstID && secondID
			&& s_pairs.Partner(firstID) == secondID;
		bool vehiclePair = (vehicle && OwnCollision(firstID, secondID))
			|| (firstCharacter && secondCharacter && s_vehicles.HorseForRider(secondID)
				&& OwnCollision(secondID, firstID));
		//two riders or stowed captives sharing one horse or vehicle sit through each other
		unsigned crewHost = firstCharacter && secondCharacter ? VehicleForRider(firstID) : 0;
		bool crewPair = crewHost && VehicleForRider(secondID) == crewHost;
		if (!horsePair && !vehiclePair && !crewPair) return false;
		s_contacts.fetch_add(1, std::memory_order_relaxed);
		return true;
	}

	template<unsigned I>
	static void __fastcall CollectPoint(void* collector, void*, const hkpCdPoint* point)
	{
		//reject before the collector takes references or the proxy derives slope planes
		if (!Ignore(point->bodyA, point->bodyB)) s_addPoint[I](collector, point);
	}

	template<unsigned I>
	static void __fastcall CollectRootPoint(void* collector, void*, const hkCdPoint* point)
	{
		if (!Ignore(point->cdBody1, point->cdBody2)) s_addRootPoint[I](collector, point);
	}

	template<unsigned I>
	static void Install(unsigned pointSlot, unsigned rootSlot)
	{
		s_addPoint[I] = *(AddPoint*)pointSlot;
		s_addRootPoint[I] = *(AddRootPoint*)rootSlot;
		SafeWrite32(pointSlot, (UInt32)CollectPoint<I>);
		SafeWrite32(rootSlot, (UInt32)CollectRootPoint<I>);
	}

	void InitHooks()
	{
		if (s_ready) return;
		//hkpAllCdPointCollector and bhkCharacterPointCollector, slots 1 and 3
		Install<0>(0x104DA2C, 0x104DA34);
		Install<1>(0x10CB304, 0x10CB30C);
		s_ready = true;
		Log("mount: contact collectors chained");
	}

	static bool Refuse(unsigned rider, const char* reason)
	{
		Unbind(rider);
		if (s_refusals < kRefusalLogs) {
			++s_refusals;
			Log("mount: rider %08X pair not bound, %s", rider, reason);
		}
		return false;
	}

	bool Bind(Actor* rider, Actor* mount)
	{
		if (!rider) return false;
		if (!s_ready) return Refuse(rider->refID, "collectors unavailable");
		if (rider->IsDeleted() || !mount || mount->IsDeleted()) return Refuse(rider->refID, "actor unavailable");
		auto* r = (bhkCharacterController*)GetCharCtrl(rider);
		auto* m = (bhkCharacterController*)GetCharCtrl(mount);
		if (!r || !m || r == m) return Refuse(rider->refID, "controller unavailable");
		if (!r->refObject || !m->refObject) return Refuse(rider->refID, "proxy unavailable");
		if (!r->chrPhantom || !m->chrPhantom || !r->chrPhantom->refObject || !m->chrPhantom->refObject)
			return Refuse(rider->refID, "phantom unavailable");
		bool changed = s_pairs.HorseForRider(rider->refID) != mount->refID;
		if (!s_pairs.Bind(rider->refID, mount->refID)) return Refuse(rider->refID, "pair capacity reached");
		s_active.store(true, std::memory_order_release);
		if (changed) {
			auto* rp = (hkpWorldObject*)r->chrPhantom->refObject;
			auto* mp = (hkpWorldObject*)m->chrPhantom->refObject;
			Log("mount: pair %08X/%08X bound, controller %p/%p filter %08X/%08X",
				rider->refID, mount->refID, r, m,
				*(UInt32*)&rp->layerType, *(UInt32*)&mp->layerType);
		}
		return true;
	}

	bool BindVehicle(Actor* rider, TESObjectREFR* vehicle, unsigned hull)
	{
		if (!rider) return false;
		if (!s_ready) return Refuse(rider->refID, "collectors unavailable");
		if (rider->IsDeleted() || !vehicle || vehicle->IsDeleted() || !vehicle->GetRefNiNode())
			return Refuse(rider->refID, "vehicle unavailable");
		auto* controller = (bhkCharacterController*)GetCharCtrl(rider);
		if (!controller || !controller->refObject || !controller->chrPhantom
			|| !controller->chrPhantom->refObject)
			return Refuse(rider->refID, "rider phantom unavailable");
		unsigned id = rider->refID;
		bool changed = s_vehicles.HorseForRider(id) != vehicle->refID;
		if (changed) Unbind(id);
		if (!s_vehicles.BindRider(id, vehicle->refID)) return Refuse(id, "vehicle capacity reached");
		if (hull && hull != vehicle->refID) {
			if (!s_hulls.BindRider(id, hull)) return Refuse(id, "hull capacity reached");
		}
		else s_hulls.Unbind(id);
		s_active.store(true, std::memory_order_release);
		if (changed) Log("mount: exposed rider %08X vehicle %08X hull %08X bound", id, vehicle->refID, hull);
		return true;
	}

	unsigned VehicleForRider(unsigned rider)
	{
		unsigned horse = s_pairs.HorseForRider(rider);
		return horse ? horse : s_vehicles.HorseForRider(rider);
	}

	bool OwnCollision(unsigned rider, unsigned ref)
	{
		return ref && (VehicleForRider(rider) == ref
			|| (s_vehicles.HorseForRider(rider) && s_hulls.HorseForRider(rider) == ref));
	}

	unsigned HorseForRider(unsigned rider)
	{
		return s_pairs.HorseForRider(rider);
	}

	unsigned Partner(unsigned ref) { return s_pairs.Partner(ref); }
	bool Any() { return s_active.load(std::memory_order_acquire); }

	void Unbind(unsigned ref)
	{
		if (ref && ref == HorseWalkingCollision::ApproachHorse()) HorseWalkingCollision::SetApproachHorse(0);
		unsigned partner = s_pairs.Partner(ref);
		unsigned vehiclePartner = s_vehicles.Partner(ref);
		unsigned hullPartner = s_hulls.Partner(ref);
		s_vehicles.Unbind(ref);
		s_hulls.Unbind(ref);
		if (vehiclePartner) s_hulls.Unbind(vehiclePartner);
		if (hullPartner) s_vehicles.Unbind(hullPartner);
		s_pairs.Unbind(ref);
		s_active.store(s_pairs.Any() || s_vehicles.Any(), std::memory_order_release);
		if (partner) Log("mount: pair %08X/%08X unbound", ref, partner);
		if (vehiclePartner) Log("mount: exposed pair %08X/%08X unbound", ref, vehiclePartner);
	}

	void Reset()
	{
		HorseWalkingCollision::SetApproachHorse(0);
		s_pairs.Reset();
		s_vehicles.Reset();
		s_hulls.Reset();
		s_active.store(false, std::memory_order_release);
		s_contacts.store(0, std::memory_order_relaxed);
		s_refusals = 0;
	}

	void Update()
	{
		static unsigned frames = 0;
		if (++frames < kLogFrames) return;
		frames = 0;
		unsigned contacts = s_contacts.exchange(0, std::memory_order_relaxed);
		if (contacts) Log("mount: filtered %u partner contacts", contacts);
	}
}
