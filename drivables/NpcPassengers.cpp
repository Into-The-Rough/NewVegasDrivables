#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/RideContinuation.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/DriverSeatApi.h"
#include "drivables/HorseFalls.h"
#include "drivables/RideCrews.h"
#include "drivables/RiderOrders.h"
#include "drivables/RiderOutfit.h"
#include "drivables/Traffic.h"
#include "drivables/NpcPassengers.h"
#include "drivables/ReferenceMoveApi.h"
#include "drivables/SceneApi.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/SeatedBodyPolicy.h"
#include "drivables/SpawnRetirement.h"

namespace Drivables::NpcPassengers {
	static UInt32 Refuse(const char** error, const char* why)
	{
		if (error) *error = why;
		return 0;
	}

	static bool SeatFits(const Config& cfg, UInt32 slot)
	{
		const PassengerSeatConfig& seat = cfg.passengerSeats[slot];
		return SeatOccupancy::SeatAuthored(cfg, slot, seat) && !seat.skeleton[0] && !seat.enclosed;
	}

	struct Admission {
		UInt32 vehicleID = 0, slot = kPassengerCapacity, idleID = 0;
		NiVector3 driverSeat = {};
	};

	static bool Open(const Config& cfg)
	{
		return SeatedBodyPolicy::Seats(HasExposedRider(cfg), HasEnclosedCabin(cfg));
	}

	//a body of this kind may sit in the slot: the player also behind a machine's rider and at the open door of a cabin
	static bool SeatOpen(const Config& cfg, UInt32 slot, SeatOccupancy::Kind kind)
	{
		if (!SeatFits(cfg, slot)) return false;
		if (kind != SeatOccupancy::kPlayer) return Open(cfg);
		return SeatedBodyPolicy::SeatsPlayer(cfg.livingMount, HasEnclosedCabin(cfg) && !cfg.passengerSeats[slot].door);
	}

	UInt32 Seats(const Config& cfg)
	{
		if (!Open(cfg)) return 0;
		UInt32 count = cfg.numCompanions < kPassengerCapacity ? cfg.numCompanions : kPassengerCapacity, seats = 0;
		for (UInt32 i = 0; i < count; i++)
			if (SeatFits(cfg, i)) seats++;
		return seats;
	}

	//the live ride, a free authored seat a real body can hold, its idle and the driver anchor it is measured from
	static bool Admit(TESObjectREFR* vehicle, UInt32 seatNumber, Admission& out, const char** error,
		SeatOccupancy::Kind kind = SeatOccupancy::kNpc)
	{
		if (kind == SeatOccupancy::kNpc && !s_cfgGlobal.npcPassengers)
			return Refuse(error, "NPC passengers are off, bNpcPassengers=0.");
		if (!vehicle || vehicle->IsDeleted() || !vehicle->parentCell) return Refuse(error, "Select the vehicle.");
		VehicleSessionState* bank = SessionForVehicle(vehicle->refID);
		if (!bank || !IsAiBank(bank) || !bank->driving || !bank->aiDriving)
			return Refuse(error, "No AI ride is driving this vehicle.");
		const Config& cfg = bank->cfg;
		if (kind != SeatOccupancy::kPlayer && !Open(cfg))
			return Refuse(error, "This ride's rider pairing or enclosed cabin cannot seat a passenger body.");
		if (!HorseFalls::KnockRefusalReady()) return Refuse(error, "The knockdown hooks are not installed.");
		UInt32 count = cfg.numCompanions < kPassengerCapacity ? cfg.numCompanions : kPassengerCapacity;
		UInt32 slot = kPassengerCapacity;
		SeatOccupancy::OccupantInfo info;
		if (seatNumber) {
			if (seatNumber > count || !SeatOpen(cfg, seatNumber - 1, kind))
				return Refuse(error, "That seat is not an authored passenger seat a body of this kind can take.");
			if (SeatOccupancy::Inspect(vehicle->refID, seatNumber - 1, info)) return Refuse(error, "That seat is taken.");
			slot = seatNumber - 1;
		} else
			for (UInt32 i = 0; i < count && slot == kPassengerCapacity; i++)
				if (SeatOpen(cfg, i, kind) && !SeatOccupancy::Inspect(vehicle->refID, i, info)) slot = i;
		if (slot == kPassengerCapacity) return Refuse(error, "No free authored passenger seat a body of this kind can take.");
		const PassengerSeatConfig& seat = cfg.passengerSeats[slot];
		UInt32 idleID = seat.idleLow ? SiblingFormID(vehicle, seat.idleLow) : (cfg.aiDriverIdle ? cfg.aiDriverIdle : kPassengerIdle);
		TESForm* idle = LookupForm(idleID);
		if (!idle || idle->typeID != kFormType_TESIdleForm) return Refuse(error, "The seat idle is missing.");
		{
			BankScope scope(bank);
			if (!ResolveDriverBodySeat(vehicle, out.driverSeat)) return Refuse(error, "The vehicle has no driver seat.");
		}
		if (!SeatOccupancy::IsOpen(vehicle->refID) && !SeatOccupancy::OpenVehicle(vehicle->refID, bank, false))
			return Refuse(error, "Every seat table is in use.");
		out.vehicleID = vehicle->refID;
		out.slot = slot;
		out.idleID = idleID;
		return true;
	}

	//engine calls on the way here can dispatch package events, the ride is read again before the seat is taken
	static bool Take(const Admission& admitted, UInt32 actorID, SeatOccupancy::Kind kind = SeatOccupancy::kNpc)
	{
		VehicleSessionState* bank = SessionForVehicle(admitted.vehicleID);
		SeatOccupancy::OccupantInfo info;
		return bank && IsAiBank(bank) && bank->driving && SeatOccupancy::IsOpen(admitted.vehicleID)
			&& !SeatOccupancy::Inspect(admitted.vehicleID, admitted.slot, info)
			&& SeatOccupancy::Seat(admitted.vehicleID, admitted.slot, actorID, kind, bank->cfg,
				bank->cfg.passengerSeats[admitted.slot], admitted.driverSeat, admitted.idleID, true);
	}

	UInt32 Spawn(TESObjectREFR* vehicle, TESForm* base, UInt32 seatNumber, TESForm* orders, UInt32* seatOut, const char** error)
	{
		if (!base || base->typeID != kFormType_TESNPC) return Refuse(error, "The passenger base must be an NPC.");
		Admission admitted;
		if (!Admit(vehicle, seatNumber, admitted, error)) return 0;
		const Config& cfg = SessionForVehicle(admitted.vehicleID)->cfg;
		float lift = cfg.seatZOffset < 380.0f ? 380.0f : cfg.seatZOffset;
		const char* vehicleName = vehicle->baseForm ? vehicle->baseForm->GetEditorID() : nullptr;
		TESObjectREFR* spawned = ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(
			vehicle, base, 1, 0, 0, 0);
		if (!spawned || !spawned->IsActor()) {
			if (spawned) SafeDeleteSpawnedRef(spawned);
			return Refuse(error, "The passenger did not spawn.");
		}
		UInt32 actorID = spawned->refID;
		Traffic::ForgetRecycledID(actorID);
		RiderOutfit::Dress(spawned);
		if (orders) RiderOrders::Take((Actor*)spawned, orders);
		//the body streams in above the ride where its capsule is held, never inside the hull
		vehicle = SeatOccupancy::ResolveVehicle(admitted.vehicleID);
		if (vehicle) MoveToRef(spawned, vehicle, 0, 0, lift);
		if (LookupForm(actorID) != spawned || !Take(admitted, actorID)) {
			if (LookupForm(actorID) == spawned) SafeDeleteSpawnedRef(spawned);
			return Refuse(error, "The ride changed while the passenger spawned.");
		}
		const char* baseName = base->GetEditorID();
		Log("npc passenger: %s %08X seat %u given %s %08X, idle %08X, %s cab", vehicleName && *vehicleName ? vehicleName : "vehicle",
			admitted.vehicleID, admitted.slot + 1, baseName && *baseName ? baseName : "npc", actorID, admitted.idleID,
			HasExposedOccupants(cfg) ? "open" : "closed");
		if (seatOut) *seatOut = admitted.slot + 1;
		return actorID;
	}

	UInt32 Add(TESObjectREFR* vehicle, TESForm* base, UInt32 seatNumber, const char** error)
	{
		UInt32 seat = 0;
		UInt32 actorID = Spawn(vehicle, base, seatNumber, nullptr, &seat, error);
		if (actorID) RideCrews::Join(vehicle->refID, seat, actorID);
		return actorID;
	}

	bool Seat(TESObjectREFR* vehicle, Actor* actor, UInt32 seatNumber, const char** error)
	{
		if (!actor || actor->IsDeleted() || actor->GetDead() || !seatNumber) return Refuse(error, "The crew member is gone.");
		Admission admitted;
		UInt32 actorID = actor->refID;
		if (!Admit(vehicle, seatNumber, admitted, error)) return false;
		if (!Take(admitted, actorID)) return Refuse(error, "The ride changed while the crew member boarded.");
		Log("npc passenger: %08X back in seat %u of %08X", actorID, admitted.slot + 1, admitted.vehicleID);
		return true;
	}

	bool SeatBody(TESObjectREFR* vehicle, Actor* body, UInt32 seatNumber, SeatOccupancy::Kind kind, UInt32* seatOut,
		const char** error)
	{
		if (!body || body->IsDeleted() || body->GetDead()) return Refuse(error, "There is no living body to seat.");
		Admission admitted;
		UInt32 actorID = body->refID;
		if (!Admit(vehicle, seatNumber, admitted, error, kind)) return false;
		if (!Take(admitted, actorID, kind)) return Refuse(error, "The ride changed while the seat was taken.");
		if (seatOut) *seatOut = admitted.slot + 1;
		return true;
	}
}
