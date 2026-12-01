#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "RideRequests.h"
#include "RiderJourneys.h"
#include "RideRequestsAccess.h"
#include "RideReadiness.h"
#include "SessionLimits.h"
#include "VehicleProfiles.h"
#include "VehicleAccess.h"
#include "VehicleServiceAccess.h"
#include "ReferenceMoveApi.h"
#include "RideBoarding.h"
#include "SceneApi.h"
#include "Racing.h"
#include "Rotorcraft.h"
#include "OneBody.h"
#include "RideCrews.h"
#include "PilotAim.h"
#include "PlayerSeat.h"
#include "Log.h"
#include <cstdio>
#include <cstring>
#include <vector>

namespace Drivables
{
	//4 adds the seat the player rode in, 5 the route marks behind the ride and the stop it stood at
	constexpr UInt32 kRideRecordVersion = 7;
	static RideRequests::Request s_pendingRides[kMaxAiSessions];
	static std::vector<RideRequests::SavedRide> s_rideResumes;

	bool RideRequests::Submit(const RideRequests::Request& req, const char** outError)
	{
		TESForm* f = LookupForm(req.vehID);
		TESObjectREFR* veh = f && (f->IsActor() || f->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)f : nullptr;
		TESForm* driverForm = req.driverID ? LookupForm(req.driverID) : nullptr;
		Actor* driver = driverForm && driverForm->IsActor() ? (Actor*)driverForm : nullptr;
		if (req.driverID && (!driver || driver->IsDeleted() || driver->GetDisabled() || driver->GetDead())) {
			if (outError) *outError = "The driver is unavailable.";
			return false;
		}
		if (!Racing::MayUse(req.vehID,req.driverID)) {
			if (outError) *outError = "Race cars are assigned to their drivers.";
			return false;
		}
		if (!RiderJourneys::MayBoard(req.vehID, req.driverID, req.source)) {
			if (outError) *outError = "The journey rider must reach this bicycle before boarding.";
			return false;
		}
		if (veh && !req.targetID && req.source != kRide_Companion && !req.lent && !VehicleAccess::NpcMayUse(veh, driver)
			&& !(req.source == kRide_Script && VehicleAccess::LentToCompanion(veh, driver))) {
			if (outError) *outError = "The vehicle is unavailable to this driver.";
			return false;
		}
		const char* refusal = veh ? RideRefusal(veh) : "The vehicle is gone.";
		if (refusal) {
			if (outError) *outError = refusal;
			return false;
		}
		if (!req.targetID && req.navMode == kNav_Route) {
			char path[192];
			if (req.routeFile[0])
				snprintf(path, sizeof path,
					"Data\\config\\drivables\\routes\\%s.txt", req.routeFile);
			else RideRequestsAccess::DefaultRoutePath(path, sizeof path);
			FILE* probe = nullptr;
			fopen_s(&probe, path, "r");
			if (!probe) {
				if (outError) *outError = "No recorded route to drive.";
				return false;
			}
			fclose(probe);
		}
		if (!AiVehicleReady(veh) || !AiDriverReady(req.driverID)) {
			for (UInt32 i = 0; i < kMaxAiSessions; i++)
				if (s_pendingRides[i].vehID == req.vehID) {
					s_pendingRides[i] = req;
					return true;
				}
			for (UInt32 i = 0; i < kMaxAiSessions; i++)
				if (!s_pendingRides[i].vehID) {
					s_pendingRides[i] = req;
					if (req.source == kRide_Hotkey)
						CornerMessage("The driver is getting ready.");
					Log("ai: ride %08X queued until its body is ready", req.vehID);
					return true;
				}
			if (outError) *outError = "Too many rides are getting ready.";
			return false;
		}
		return RideRequestsAccess::Begin(veh, req, outError);
	}

	void StartAiRide(TESObjectREFR* veh)
	{
		RideRequests::Request req;
		req.vehID = veh ? veh->refID : 0;
		const char* err = nullptr;
		if (!RideRequests::Submit(req, &err) && err) CornerMessage(err);
	}

	void RideRequests::Update(float dt)
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			RideRequests::Request& pending = s_pendingRides[i];
			if (!pending.vehID) continue;
			pending.time += dt;
			TESForm* form = LookupForm(pending.vehID);
			TESObjectREFR* veh = form && (form->IsActor()
				|| form->typeID == kFormType_TESObjectREFR)
				? (TESObjectREFR*)form : nullptr;
			//post-load resumes wait out the slower cell stream
			float limit = pending.resumed || pending.source == kRide_Script || pending.source == kRide_Race
					|| pending.source == kRide_Companion
				? 15.0f
				: 5.0f;
			TESForm* driverForm = pending.driverID ? LookupForm(pending.driverID) : nullptr;
			Actor* driver = driverForm && driverForm->IsActor() ? (Actor*)driverForm : nullptr;
			bool driverGone = pending.driverID && (!driver || driver->IsDeleted()
				|| driver->GetDisabled() || driver->GetDead());
			if (driverGone || !AiVehicleAlive(veh) || pending.time > limit) {
				bool alive = AiVehicleAlive(veh);
				PlayerCharacter* pc = PlayerCharacter::GetSingleton();
				Log("ai: pending ride %08X abandoned after %.1fs, driver gone %d, vehicle alive %d ready %d, driver ready %d, waiting on %s, %d/%d cells from you",
					pending.vehID, pending.time, int(driverGone), int(alive), int(alive && AiVehicleReady(veh)),
					int(!driverGone && AiDriverReady(pending.driverID)), AiVehicleUnready(veh),
					veh && pc ? int(floorf(veh->position.x / 4096) - floorf(pc->position.x / 4096)) : 0,
					veh && pc ? int(floorf(veh->position.y / 4096) - floorf(pc->position.y / 4096)) : 0);
				pending = RideRequests::Request();
				continue;
			}
			if (!AiVehicleReady(veh)) continue;
			if (!AiDriverReady(pending.driverID)) {
				//a driver summoned from an unloaded area only streams in after an engine
				//move, one spawned beside the vehicle just needs the wait
				if (pending.source != kRide_Traveller && pending.source != kRide_Journey
					&& !pending.driverMoved && pending.time > 1.0f) {
					pending.driverMoved = true;
					TESForm* df = LookupForm(pending.driverID);
					Actor* driver = df && df->IsActor() ? (Actor*)df : nullptr;
					if (driver && !driver->GetRefNiNode()) {
						RideBoarding::MoveLateDriver(driver, veh);
						Log("ai: pending ride %08X, driver %08X engine-moved to the vehicle for 3d",
							pending.vehID, pending.driverID);
					}
				}
				continue;
			}
			RideRequests::Request req = pending;
			pending = RideRequests::Request();
			const char* err = nullptr;
			if (!RideRequests::Submit(req, &err))
				Log("ai: pending ride %08X refused (%s)", req.vehID, err ? err : "unknown");
		}
	}

	bool StartRide(const RideRequest& request, const char** outError)
	{
		if (!request.vehicle) {
			if (outError) *outError = "No vehicle.";
			return false;
		}
		RideRequests::Request req;
		req.vehID = request.vehicle->refID;
		req.driverID = request.driver ? request.driver->refID : 0;
		req.navMode = request.navMode;
		req.source = request.source;
		req.destRefID = request.destRefID;
		req.cruise = request.cruise;
		req.aggression = request.aggression;
		req.groupLeaderVehID = request.groupLeaderVehID;
		req.groupSlot = request.groupSlot;
		req.groupSide = request.groupSide;
		req.groupBack = request.groupBack;
		req.huntTargetID = request.huntTargetID;
		req.leash = request.leash;
		req.lent = request.lent;
		req.spawnedDriverID = request.driverSpawned ? req.driverID : 0;
		if (request.routeFile)
			strncpy_s(req.routeFile, request.routeFile, _TRUNCATE);
		auto redirect = RideRequestsAccess::RedirectLive(req, outError);
		if (redirect != RideRequestsAccess::Redirect::NotLive) return redirect == RideRequestsAccess::Redirect::Done;
		return RideRequests::Submit(req, outError);
	}

	bool StartChaseRide(TESObjectREFR* vehicle, Actor* driver, UInt32 targetRefID,
		const char** outError)
	{
		if (!vehicle || !targetRefID) {
			if (outError) *outError = "No vehicle or target.";
			return false;
		}
		RideRequests::Request req;
		req.vehID = vehicle->refID;
		req.driverID = driver ? driver->refID : 0;
		req.targetID = targetRefID;
		req.source = kRide_Script;
		return RideRequests::Submit(req, outError);
	}

	bool RideRequests::Cancel(UInt32 vehicle)
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_pendingRides[i].vehID == vehicle) {
				s_pendingRides[i] = Request();
				return true;
			}
		return false;
	}

	bool RideRequests::Contains(UInt32 vehicle)
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_pendingRides[i].vehID == vehicle) return true;
		return false;
	}

	UInt32 RideRequests::PendingCount()
	{
		UInt32 count = 0;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_pendingRides[i].vehID) count++;
		return count;
	}

	bool RideRequests::DriverQueued(UInt32 actor)
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_pendingRides[i].driverID == actor && s_pendingRides[i].vehID) return true;
		return false;
	}

	void RideRequests::ClearPending()
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++) s_pendingRides[i] = Request();
	}

	void RideRequests::ClearResumes()
	{
		s_rideResumes.clear();
	}

	void RideRequests::Save(NVSESerializationInterface* ser)
	{
		UInt32 scripted = 0;
		SavedRide r;
		for (unsigned i = 0; i < kMaxAiSessions; i++)
			if (RideRequestsAccess::ReadResumableRide(i, r)) scripted++;
		if (scripted && ser->OpenRecord('DRVR', kRideRecordVersion)) {
			ser->WriteRecord32(scripted);
			for (unsigned i = 0; i < kMaxAiSessions; i++) {
				if (!RideRequestsAccess::ReadResumableRide(i, r)) continue;
				ser->WriteRecord32(r.vehID);
				ser->WriteRecord32(r.driverID);
				ser->WriteRecord32(r.targetID);
				ser->WriteRecord8(r.navMode);
				ser->WriteRecord32(r.destRefID);
				ser->WriteRecordData(&r.cruise, 4);
				ser->WriteRecordData(&r.aggression, 4);
				ser->WriteRecordData(r.routeFile, 96);
				ser->WriteRecord8(r.source);
				ser->WriteRecord8(r.spawnedDriver ? 1 : 0);
				RideCrews::Members(r.vehID, r.crew);
				for (UInt32 member : r.crew) ser->WriteRecord32(member);
				ser->WriteRecord8(r.playerSeat);
				ser->WriteRecord16(r.marksPassed);
				ser->WriteRecord8(r.standing ? 1 : 0);
				ser->WriteRecord8(r.aim);
				ser->WriteRecord8(r.paceStep);
				ser->WriteRecord8(r.liftStep);
				ser->WriteRecord8(r.lent ? 1 : 0);
				if (r.playerSeat) Log("ride %08X saved with the player in seat %u", r.vehID, r.playerSeat);
				if (r.crew[0] || r.crew[1] || r.crew[2])
					Log("ride %08X saved with its crew %08X/%08X/%08X", r.vehID, r.crew[0], r.crew[1], r.crew[2]);
			}
			Log("saved %u rides for resume", scripted);
		}
	}

	void RideRequests::Load(NVSESerializationInterface* ser, UInt32 version)
	{
		if (version < 1 || version > kRideRecordVersion) {
			Log("ride record version %u unknown, no rides resumed", version);
			return;
		}
		UInt32 count = ser->ReadRecord32();
		if (count > kMaxAiSessions) { Log("ride record count %u refused", count); return; }
		for (UInt32 i = 0; i < count; i++) {
			SavedRide r;
			UInt32 vehID = ser->ReadRecord32();
			UInt32 driverID = ser->ReadRecord32();
			UInt32 targetID = ser->ReadRecord32();
			r.navMode = ser->ReadRecord8();
			UInt32 destID = ser->ReadRecord32();
			ser->ReadRecordData(&r.cruise, 4);
			ser->ReadRecordData(&r.aggression, 4);
			ser->ReadRecordData(r.routeFile, 96);
			r.routeFile[95] = 0;
			if (version >= 2) {
				r.source = ser->ReadRecord8();
				r.spawnedDriver = ser->ReadRecord8() != 0;
			}
			UInt32 crew[3] = {};
			if (version >= 3)
				for (UInt32& member : crew) member = ser->ReadRecord32();
			if (version >= 4) r.playerSeat = ser->ReadRecord8();
			if (version >= 5) {
				r.marksPassed = ser->ReadRecord16();
				r.standing = ser->ReadRecord8() != 0;
			}
			if (version >= 6) {
				r.aim = ser->ReadRecord8();
				r.paceStep = ser->ReadRecord8();
				r.liftStep = ser->ReadRecord8();
			} else if (r.playerSeat && r.navMode == kNav_Destination && !destID) {
				//before version 6 a ride under a pilot aim was written with the aim's moving point as its mode
				r.navMode = kNav_Wander;
				r.cruise = 0;
			}
			if (version >= 7) r.lent = ser->ReadRecord8() != 0;
			//a passenger deleted since the save, or one whose id no longer resolves, leaves its seat empty
			for (UInt32 seat = 0; seat < 3; seat++)
				if (crew[seat] && !ser->ResolveRefID(crew[seat], &r.crew[seat])) r.crew[seat] = 0;
			if (r.source != kRide_Script && r.source != kRide_Hotkey) continue;
			if (!ser->ResolveRefID(vehID, &r.vehID)) continue;
			if (driverID && !ser->ResolveRefID(driverID, &r.driverID)) r.driverID = 0;
			if (targetID && !ser->ResolveRefID(targetID, &r.targetID)) r.targetID = 0;
			if (destID && !ser->ResolveRefID(destID, &r.destRefID)) r.destRefID = 0;
			s_rideResumes.push_back(r);
		}
		Log("loaded %u rides for resume", (UInt32)s_rideResumes.size());
	}

	void RideRequests::Resume()
	{
		for (auto& r : s_rideResumes) {
			//a chase needs its driver and its target back, a hull with neither stays parked
			if (r.source == kRide_Hotkey) {
				TESForm* df = r.driverID ? LookupForm(r.driverID) : nullptr;
				Actor* driver = df && df->IsActor() ? (Actor*)df : nullptr;
				if (!driver || driver->GetDead() || !r.targetID) {
					Log("ai: chase %08X not resumed, driver %08X %s target %08X", r.vehID, r.driverID,
						!driver ? "missing" : driver->GetDead() ? "dead" : "ok", r.targetID);
					continue;
				}
			}
			Request req;
			req.vehID = r.vehID;
			req.driverID = r.driverID;
			req.targetID = r.targetID;
			req.navMode = r.navMode;
			req.source = r.source;
			req.resumed = true;
			req.spawnedDriverID = r.spawnedDriver ? r.driverID : 0;
			req.lent = r.lent;
			req.destRefID = r.destRefID;
			req.cruise = r.cruise;
			req.aggression = r.aggression;
			memcpy(req.routeFile, r.routeFile, sizeof req.routeFile);
			req.marksPassed = r.marksPassed;
			req.standing = r.standing;
			for (UInt32 i = 0; i < kMaxAiSessions; i++)
				if (!s_pendingRides[i].vehID) {
					s_pendingRides[i] = req;
					Config* profile = ProfileForForm(OneBody::ProfileFormForHull(r.vehID));
					if (profile && IsVtolAircraft(*profile)) Rotorcraft::PrepareResume(r.vehID);
					Log("ai: %s %08X queued for resume", r.source == kRide_Hotkey ? "chase" : "scripted ride", r.vehID);
					RideCrews::Restore(r.vehID, r.crew);
					PilotAim::Restore(r.vehID, r.aim);
					if (r.playerSeat) PlayerSeat::Resume(r.vehID, r.playerSeat, r.paceStep, r.liftStep);
					break;
				}
		}
		s_rideResumes.clear();
	}
}
