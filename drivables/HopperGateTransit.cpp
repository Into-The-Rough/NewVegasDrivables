#include "nvse/GameAPI.h"
#include "nvse/PluginAPI.h"
#include "HopperGateTransit.h"
#include "HopperGateTransitAccess.h"
#include "HopperGateWorld.h"
#include "RideTransitionAccess.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "HudApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::HopperGateTransit
{
	namespace World = HopperGateWorld;
	namespace Access = HopperGateTransitAccess;
	using Observation = World::Observation;
	enum class Phase { Idle, Pending, Activating, Travelling, Settling, LoadingHull, Recovering };
	struct State
	{
		Phase phase = Phase::Idle;
		World::Gate gate;
		Access::Rider rider;
		NiVector3 stand = {};
		float heading = 0, elapsed = 0, settled = 0, clearance = 0, retry = 0;
		bool moved = false;
	};
	static State s_state;
	static unsigned s_generation = 0;
	static bool s_busy = false, s_loaded = false;
	constexpr float kActivationTimeout = 3.0f, kTravelTimeout = 60.0f;
	constexpr float kSettleSeconds = 0.25f, kHullTimeout = 5.0f;
	//a blocked arrival is searched again as the player moves, then placed on the best partial fit
	constexpr float kArrivalRetrySeconds = 4.0f, kArrivalRetryPeriod = 0.5f;

	struct Guard
	{
		Guard() { s_busy = true; }
		~Guard() { s_busy = false; }
	};

	//the rider is culled and the screen held black from the gate until the seat is bound again
	namespace Veil {
		constexpr float kRevealSeconds = 0.4f;
		static bool s_holding = false;
		static float s_alpha = 0, s_shown = -1;

		static void Cull(bool culled)
		{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (pc) RideTransitionAccess::CullPlayer(pc, culled);
		}

		static void Show(float alpha)
		{
			if (alpha == s_shown) return;
			UInt8* tile = HudTileChild(HudRootTile(), "vehHopperGateSCR");
			if (!tile) return;
			TileFloat(tile, "alpha", alpha);
			s_shown = alpha;
		}

		void Hold()
		{
			if (s_holding) return;
			s_holding = true;
			s_alpha = 255.0f;
			Cull(true);
			Show(s_alpha);
			Log("hopper gate: rider veiled");
		}

		void Release()
		{
			if (!s_holding) return;
			s_holding = false;
			Cull(false);
			Log("hopper gate: rider revealed");
		}

		void Update(float dt)
		{
			if (!std::isfinite(dt) || dt < 0) dt = 0;
			if (dt > 0.1f) dt = 0.1f;
			//the dismount's deferred pov restore unculls the rider a few frames in, the veil re-asserts it
			if (s_holding) Cull(true);
			float target = s_holding ? 255.0f : 0;
			float step = 255.0f * dt / kRevealSeconds;
			if (s_alpha < target) s_alpha = s_alpha + step < target ? s_alpha + step : target;
			else if (s_alpha > target) s_alpha = s_alpha - step > target ? s_alpha - step : target;
			Show(s_alpha);
		}
	}

	bool Active() { return s_state.phase != Phase::Idle; }
	unsigned Generation() { return s_generation; }

	void Reset(const char* reason)
	{
		if (Active()) Log("hopper gate: reset %s vehicle %08X phase %u", reason,
			s_state.gate.vehicleID, unsigned(s_state.phase));
		++s_generation;
		s_state = {};
		s_loaded = false;
		Veil::Release();
	}

	static bool Current(unsigned generation)
	{
		return s_generation == generation && Active();
	}

	static void Park(const char* reason)
	{
		const auto gate = s_state.gate;
		const bool moved = s_state.moved;
		const unsigned generation = s_generation;
		Log("hopper gate: parked %08X (%s), moved %u", gate.vehicleID, reason, moved);
		//the source door is only an anchor for the same reference, never a player teleport
		bool returned = !moved || World::Move(gate, gate.origin, gate.originHeading, true);
		if (!Current(generation)) return;
		if (moved && returned) {
			if (!World::Orient(gate, gate.originHeading))
				Log("hopper gate: source heading could not be restored for %08X", gate.vehicleID);
			if (!Current(generation)) return;
		}
		Reset(reason);
		CornerMessage(returned ? "Your Hopper waits on the departure side of the gate."
			: "Hopper travel stopped. Your Hopper remains where it was last placed.");
	}

	static void Resume(bool returning)
	{
		const auto gate = s_state.gate;
		const auto rider = s_state.rider;
		const unsigned generation = s_generation;
		const NiVector3 point = returning ? gate.origin : s_state.stand;
		if (!World::Ready(gate, point, returning)) return;
		if (!World::Place(gate, point, returning ? gate.originHeading : s_state.heading, returning,
			returning ? gate.height : s_state.clearance)) {
			if (Current(generation)) Park("placement failed");
			return;
		}
		if (!Current(generation)) return;
		//resuming may run animation callbacks; never overwrite a reset or a newer ride
		//the gate dismount leaves the weapon drawn and the seat would holster it after the reveal
		if (PlayerCharacter* pc = PlayerCharacter::GetSingleton()) {
			if (pc->baseProcess && pc->baseProcess->IsWeaponOut()) pc->baseProcess->SetWeaponOut(pc, false);
			if (pc->baseProcess && pc->baseProcess->GetWantsWeaponOut()) pc->SetWantsWeaponOut(false);
		}
		bool resumed = Access::Resume(gate.vehicleID, rider);
		if (!Current(generation)) return;
		if (resumed) {
			Log("hopper gate: %s %08X", returning ? "resumed at departure" : "arrived and riding", gate.vehicleID);
			Reset("resumed");
		}
		else Park("ride resume refused");
	}

	bool TryActivate(UInt32 vehicleID, UInt32 crosshairID, bool settled)
	{
		if (Active() || s_busy) return true;
		Guard guard;
		World::Gate gate;
		if (!World::Find(vehicleID, crosshairID, gate)) return false;
		if (!settled) {
			Log("hopper gate: %08X in reach, wait for Hopper %08X to settle", gate.doorID, vehicleID);
			CornerMessage("Let the Hopper settle before using the gate.");
			return true;
		}
		++s_generation;
		s_state = {};
		s_state.phase = Phase::Pending;
		s_state.gate = gate;
		s_state.rider = Access::Capture();
		Log("hopper gate: queued %08X through %08X to world %08X", vehicleID, gate.doorID, gate.destinationWorldID);
		return true;
	}

	void Finish()
	{
		if (s_busy || s_state.phase != Phase::Pending) return;
		Guard guard;
		const unsigned generation = s_generation;
		if (!World::Eligible(s_state.gate)) { Reset("gate changed before activation"); return; }
		s_state.phase = Phase::Activating;
		bool stopped = Access::Suspend(s_state.gate.vehicleID);
		if (!Current(generation)) return;
		if (!stopped) { Reset("ride changed before suspension"); return; }
		Log("hopper gate: physics released for %08X", s_state.gate.vehicleID);
		Veil::Hold();
	}

	void Update(float dt, bool playable)
	{
		Veil::Update(dt);
		if (!Active() || s_busy || s_state.phase == Phase::Pending || s_loaded) return;
		Guard guard;
		const unsigned generation = s_generation;
		//a script or player can start another ride while the door script is running
		if (Access::CurrentRide()) { Reset("another ride began"); return; }
		if (!World::VehicleValid(s_state.gate.vehicleID)) { Reset("Hopper unavailable"); return; }
		const Observation observation = World::Observe(s_state.gate);
		if (std::isfinite(dt) && dt > 0 && playable) s_state.elapsed += dt < 0.1f ? dt : 0.1f;
		if (observation == Observation::Dead || observation == Observation::ForeignRequest
			|| observation == Observation::Elsewhere) { Park("travel interrupted"); return; }
		const float timeout = s_state.phase == Phase::LoadingHull || s_state.phase == Phase::Recovering
			? kHullTimeout : kTravelTimeout;
		if (s_state.elapsed >= timeout) { Park("travel timed out"); return; }
		if (observation == Observation::Missing) return;
		if (observation == Observation::DoorRequest || observation == Observation::DoorFade) {
			if (s_state.phase == Phase::Activating) s_state.phase = Phase::Travelling;
			return;
		}
		if (s_state.phase == Phase::Activating) {
			if (observation == Observation::Destination) { Park("player moved before activation"); return; }
			if (!World::Eligible(s_state.gate)) { s_state.phase = Phase::Recovering; s_state.elapsed = 0; }
			else if (playable) {
				//set the phase before activation: scripts can save or recursively enter the loop
				s_state.phase = Phase::Travelling;
				bool issued = World::Activate(s_state.gate);
				if (!Current(generation)) return;
				if (issued) { s_state.elapsed = 0; return; }
				s_state.phase = Phase::Activating;
			}
			if (s_state.elapsed >= kActivationTimeout) { s_state.phase = Phase::Recovering; s_state.elapsed = 0; }
			return;
		}
		if (!playable || observation == Observation::Loading) return;
		if (s_state.phase == Phase::Recovering) {
			if (observation == Observation::Source) Resume(true);
			else if (observation == Observation::Destination) {
				s_state.phase = Phase::Settling;
				s_state.elapsed = s_state.settled = s_state.retry = 0;
			}
			if (Current(generation) && s_state.elapsed >= kHullTimeout) Park("saved ride could not resume");
			return;
		}
		if (s_state.phase == Phase::Travelling) {
			if (observation == Observation::Destination) {
				s_state.phase = Phase::Settling;
				s_state.elapsed = s_state.settled = s_state.retry = 0;
				Log("hopper gate: player arrived, checking clearance for %08X", s_state.gate.vehicleID);
			}
			else if (observation == Observation::Source && s_state.elapsed >= kActivationTimeout) {
				s_state.phase = Phase::Recovering;
				s_state.elapsed = 0;
				Log("hopper gate: activation refused or cancelled for %08X", s_state.gate.doorID);
			}
			return;
		}
		if (observation != Observation::Destination) { Park("arrival changed"); return; }
		if (s_state.phase == Phase::Settling) {
			if (std::isfinite(dt) && dt > 0) s_state.settled += dt < 0.1f ? dt : 0.1f;
			if (s_state.settled < kSettleSeconds) return;
			if (std::isfinite(dt) && dt > 0) s_state.retry -= dt < 0.1f ? dt : 0.1f;
			if (s_state.retry > 0) return;
			bool lastResort = s_state.settled >= kSettleSeconds + kArrivalRetrySeconds;
			World::Arrival arrival;
			bool found = World::FindArrival(s_state.gate, lastResort, arrival);
			if (!Current(generation)) return;
			if (!found) {
				if (lastResort) Park("arrival blocked");
				else s_state.retry = kArrivalRetryPeriod;
				return;
			}
			const NiVector3 point = arrival.position;
			const float heading = arrival.heading;
			s_state.stand = point;
			s_state.heading = heading;
			s_state.clearance = arrival.clearance;
			s_state.phase = Phase::LoadingHull;
			s_state.elapsed = 0;
			s_state.moved = true;
			const auto gate = s_state.gate;
			bool moved = World::Move(gate, point, heading, false);
			if (Current(generation) && !moved) Park("move refused");
			return;
		}
		if (s_state.phase == Phase::LoadingHull) {
			Resume(false);
			if (Current(generation) && s_state.elapsed >= kHullTimeout) Park("destination hull did not load");
		}
	}

	struct Record
	{
		UInt32 vehicleID, doorID, linkedDoorID, sourceWorldID, destinationWorldID;
		NiVector3 origin, destination;
		float originHeading, halfWidth, height, lift;
		NiVector3 stand;
		float heading;
		NiVector3 riderRotation;
		UInt32 flags;
	};
	static_assert(sizeof(Record) == 92);
	constexpr UInt32 kThirdPerson = 1u << 8, kRotationValid = 1u << 9, kMoved = 1u << 10;

	void Save(NVSESerializationInterface* ser)
	{
		if (!Active()) return;
		const UInt32 ride = Access::CurrentRide();
		if ((ride && ride != s_state.gate.vehicleID) || !ser->OpenRecord('HGTR', 1)) return;
		const auto& g = s_state.gate;
		const auto& r = s_state.rider;
		Record record = { g.vehicleID, g.doorID, g.linkedDoorID, g.sourceWorldID, g.destinationWorldID,
			g.origin, g.destination, g.originHeading, g.halfWidth, g.height, g.lift,
			s_state.stand, s_state.heading, r.rotation, UInt32(r.controlFlags)
				| (r.wasThirdPerson ? kThirdPerson : 0) | (r.rotationValid ? kRotationValid : 0)
				| (s_state.moved ? kMoved : 0) };
		ser->WriteRecordData(&record, sizeof(record));
		Log("hopper gate: saved transit for %08X moved %u", g.vehicleID, s_state.moved);
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		Reset("load record");
		Record record = {};
		if (version != 1 || length != sizeof(record)
			|| ser->ReadRecordData(&record, sizeof(record)) != sizeof(record)) return;
		UInt32* ids[] = { &record.vehicleID, &record.doorID, &record.linkedDoorID,
			&record.sourceWorldID, &record.destinationWorldID };
		for (auto id : ids) {
			UInt32 resolved = 0;
			if (!*id || !ser->ResolveRefID(*id, &resolved) || !resolved) return;
			*id = resolved;
		}
		const float values[] = { record.origin.x, record.origin.y, record.origin.z,
			record.destination.x, record.destination.y, record.destination.z, record.originHeading,
			record.halfWidth, record.height, record.lift, record.stand.x, record.stand.y, record.stand.z,
			record.heading, record.riderRotation.x, record.riderRotation.y, record.riderRotation.z };
		for (float value : values) if (!std::isfinite(value)) return;
		if (record.halfWidth < 36 || record.halfWidth > 512 || record.height < 200 || record.height > 1024
			|| std::fabs(record.lift) > 512 || (record.flags & ~(255u | kThirdPerson | kRotationValid | kMoved))
			|| record.doorID == record.linkedDoorID) return;
		s_state.gate = { record.vehicleID, record.doorID, record.linkedDoorID, record.sourceWorldID,
			record.destinationWorldID, record.origin, record.destination, record.originHeading,
			record.halfWidth, record.height, record.lift };
		s_state.rider = { UInt8(record.flags), (record.flags & kThirdPerson) != 0,
			(record.flags & kRotationValid) != 0, record.riderRotation };
		s_state.stand = record.stand;
		s_state.heading = record.heading;
		s_state.moved = (record.flags & kMoved) != 0;
		s_state.phase = Phase::Recovering;
		s_loaded = true;
	}

	void OnPostLoad(bool succeeded)
	{
		if (!succeeded) { Reset("failed load"); return; }
		s_loaded = false;
		if (Active()) {
			Log("hopper gate: recovering saved transit for %08X", s_state.gate.vehicleID);
			Veil::Hold();
		}
	}
}
