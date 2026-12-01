#include "VehicleRadio.h"
#include "Log.h"

struct NiVector3;
namespace Drivables { void PlayOneShotVol(const char* file, float vol, const NiVector3* at = nullptr); }

#include "../nvse/GameAPI.h"
#include "../nvse/GameData.h"
#include "../nvse/GameObjects.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace Drivables::VehicleRadio
{
	static bool s_capable = false;
	static bool s_deadDash = false;
	static UInt32 s_activeVehicle = 0;
	static bool s_inputArmed = false;
	static bool s_previousToggle = false;
	static bool s_previousNext = false;
	static UInt32 s_cachedStation = 0;
	static bool s_restorePending = false;
	static bool s_restorePowerOn = false;
	static float s_restoreElapsed = 0;
	static float s_restoreRetry = 0;
	static bool s_stopPending = false;
	static float s_stopElapsed = 0;
	static float s_stopRetry = 0;
	static char s_message[128] = {};

	struct VehicleState
	{
		UInt32 vehicleRefID;
		UInt32 stationRefID;
		bool wasOn;
	};

	static std::vector<VehicleState> s_vehicleStates;

	struct NearbyStations
	{
		tList<TESObjectREFR> list;

		~NearbyStations()
		{
			//the collector allocates engine list nodes; this is BSSimpleList::RemoveAll
			ThisCall<void*>(0x46FFB0, &list);
		}
	};

	static bool Enabled()
	{
		return *(UInt8*)0x11DD434 != 0;
	}

	static TESObjectREFR* CurrentStation()
	{
		RadioEntry* entry = *(RadioEntry**)0x11DD42C;
		return entry ? entry->radioRef : nullptr;
	}

	static const char* StationName(TESObjectREFR* station)
	{
		//radio references inherit their display name from the talking activator base
		const char* name = station ? ThisCall<const char*>(0x55D520, station) : nullptr;
		return name && *name ? name : "Unknown station";
	}

	static bool SetEnabled(bool enabled)
	{
		return CdeclCall<char>(0x8324E0, (UInt8)(enabled ? 1 : 0)) != 0;
	}

	static bool Tune(TESObjectREFR* station)
	{
		return CdeclCall<char>(0x832240, station, (UInt8)1) != 0;
	}

	static void CacheCurrentStation()
	{
		if (TESObjectREFR* station = CurrentStation()) s_cachedStation = station->refID;
	}

	static VehicleState* FindVehicleState(UInt32 vehicleRefID)
	{
		for (VehicleState& state : s_vehicleStates)
			if (state.vehicleRefID == vehicleRefID) return &state;
		return nullptr;
	}

	static void RememberActiveState()
	{
		if (!s_capable || !s_activeVehicle) return;
		CacheCurrentStation();
		VehicleState* state = FindVehicleState(s_activeVehicle);
		if (!state) {
			s_vehicleStates.push_back({ s_activeVehicle, s_cachedStation, Enabled() });
			return;
		}
		state->stationRefID = s_cachedStation;
		state->wasOn = Enabled();
	}

	static void CollectStations(std::vector<TESObjectREFR*>& stations)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return;
		NearbyStations nearby;
		CdeclCall<void>(0x4FF1A0, player, &nearby.list, 0);
		for (tList<TESObjectREFR>::Node* node = nearby.list.Head(); node; node = node->next) {
			TESObjectREFR* station = node->data;
			if (!station || CdeclCall<bool>(0x79BE30, station)) continue;
			stations.push_back(station);
		}
		std::sort(stations.begin(), stations.end(), [](TESObjectREFR* a, TESObjectREFR* b) {
			int order = _stricmp(StationName(a), StationName(b));
			return order != 0 ? order < 0 : a->refID < b->refID;
		});
		stations.erase(std::unique(stations.begin(), stations.end(),
			[](TESObjectREFR* a, TESObjectREFR* b) { return a->refID == b->refID; }),
			stations.end());
	}

	static TESObjectREFR* FindStation(const std::vector<TESObjectREFR*>& stations, UInt32 refID)
	{
		if (!refID) return nullptr;
		for (TESObjectREFR* station : stations)
			if (station->refID == refID) return station;
		return nullptr;
	}

	static const char* SelectStation(TESObjectREFR* station)
	{
		if (!station) return "Radio unavailable.";
		if (Enabled()) SetEnabled(false);
		SetEnabled(true);
		if (!Enabled()) {
			Log("radio: power-on rejected by engine");
			return "Radio unavailable.";
		}
		Tune(station);
		if (!Enabled() || CurrentStation() != station) {
			SetEnabled(false);
			Log("radio: tune rejected for %08X", station ? station->refID : 0);
			return "Radio unavailable.";
		}
		s_cachedStation = station->refID;
		RememberActiveState();
		_snprintf_s(s_message, sizeof(s_message), _TRUNCATE, "Radio: %s", StationName(station));
		Log("radio: tuned %08X (%s)", station->refID, StationName(station));
		return s_message;
	}

	static const char* TogglePower()
	{
		if (Enabled()) {
			CacheCurrentStation();
			SetEnabled(false);
			if (Enabled()) {
				Log("radio: power-off rejected by engine");
				return "Radio unavailable.";
			}
			RememberActiveState();
			Log("radio: off");
			return nullptr;
		}
		std::vector<TESObjectREFR*> stations;
		CollectStations(stations);
		if (stations.empty()) {
			Log("radio: no stations in range");
			return "No radio signal.";
		}
		TESObjectREFR* station = FindStation(stations, s_cachedStation);
		return SelectStation(station ? station : stations.front());
	}

	static const char* NextStation()
	{
		std::vector<TESObjectREFR*> stations;
		CollectStations(stations);
		if (stations.empty()) {
			Log("radio: no stations in range");
			return "No radio signal.";
		}
		TESObjectREFR* current = Enabled() ? CurrentStation() : FindStation(stations, s_cachedStation);
		size_t index = 0;
		if (current) {
			auto found = std::find(stations.begin(), stations.end(), current);
			if (found != stations.end()) index = (size_t)(found - stations.begin() + 1) % stations.size();
		}
		return SelectStation(stations[index]);
	}

	static const char* UpdateRestore(float dt)
	{
		s_restoreElapsed += dt;
		s_restoreRetry -= dt;
		if (s_restoreRetry > 0) return nullptr;
		s_restoreRetry = 0.25f;
		if (!s_restorePowerOn) {
			SetEnabled(false);
			if (!Enabled()) {
				s_restorePending = false;
				RememberActiveState();
				Log("radio: restored vehicle %08X power off", s_activeVehicle);
				return nullptr;
			}
			if (s_restoreElapsed < 2.0f) return nullptr;
			s_restorePending = false;
			Log("radio: vehicle %08X power-off restore timed out", s_activeVehicle);
			return "Radio unavailable.";
		}
		std::vector<TESObjectREFR*> stations;
		CollectStations(stations);
		if (TESObjectREFR* station = FindStation(stations, s_cachedStation)) {
			const char* message = SelectStation(station);
			if (Enabled() && CurrentStation() == station) {
				s_restorePending = false;
				Log("radio: restored vehicle %08X station %08X", s_activeVehicle, s_cachedStation);
				return message;
			}
		}
		if (s_restoreElapsed < 2.0f) return nullptr;
		s_restorePending = false;
		Log("radio: vehicle %08X station %08X unavailable after %.2fs",
			s_activeVehicle, s_cachedStation, s_restoreElapsed);
		return "Stored radio signal unavailable.";
	}

	void BeginDrive(UInt32 vehicleRefID, bool capable, bool deadDash)
	{
		s_capable = capable && vehicleRefID != 0;
		s_deadDash = deadDash && !s_capable && vehicleRefID != 0;
		s_activeVehicle = s_capable ? vehicleRefID : 0;
		s_restorePending = false;
		s_restorePowerOn = false;
		if (s_capable) s_stopPending = false;
		DisarmInput();
		if (!s_capable) return;
		VehicleState* state = FindVehicleState(vehicleRefID);
		if (!state) {
			s_vehicleStates.push_back({ vehicleRefID, 0, false });
			state = &s_vehicleStates.back();
			Log("radio: vehicle %08X initialized", vehicleRefID);
		}
		s_cachedStation = state->stationRefID;
		s_restorePowerOn = state->wasOn && state->stationRefID != 0;
		if (s_restorePowerOn) {
			TESObjectREFR* current = CurrentStation();
			s_restorePending = !Enabled() || !current || current->refID != state->stationRefID;
		}
		else if (Enabled()) {
			SetEnabled(false);
			s_restorePending = Enabled();
		}
		s_restoreElapsed = 0;
		s_restoreRetry = 0;
		Log("radio: vehicle %08X recalled power %u station %08X pending %u",
			vehicleRefID, state->wasOn ? 1 : 0, state->stationRefID,
			s_restorePending ? 1 : 0);
	}

	void EndDrive()
	{
		if (s_capable) {
			RememberActiveState();
			if (Enabled()) {
				SetEnabled(false);
				s_stopPending = Enabled();
				s_stopElapsed = 0;
				s_stopRetry = 0;
				Log(s_stopPending ? "radio: vehicle %08X exit stop deferred, station %08X"
					: "radio: vehicle %08X stopped on exit, station %08X",
					s_activeVehicle, s_cachedStation);
			}
		}
		s_capable = false;
		s_deadDash = false;
		s_restorePending = false;
		s_activeVehicle = 0;
		DisarmInput();
	}

	void Reset()
	{
		EndDrive();
		s_stopPending = false;
		s_cachedStation = 0;
		s_vehicleStates.clear();
	}

	void DisarmInput()
	{
		s_inputArmed = false;
		s_previousToggle = false;
		s_previousNext = false;
	}

	const char* UpdateInput(float dt, bool toggleHeld, bool nextHeld, bool allowInput)
	{
		if (!s_capable && !s_deadDash) return nullptr;
		if (!allowInput) {
			s_inputArmed = false;
			s_previousToggle = toggleHeld;
			s_previousNext = nextHeld;
			return nullptr;
		}
		if (s_restorePending) {
			s_inputArmed = false;
			s_previousToggle = toggleHeld;
			s_previousNext = nextHeld;
			return UpdateRestore(dt);
		}
		if (!s_inputArmed) {
			s_previousToggle = toggleHeld;
			s_previousNext = nextHeld;
			if (!toggleHeld && !nextHeld) s_inputArmed = true;
			return nullptr;
		}
		bool togglePressed = toggleHeld && !s_previousToggle;
		bool nextPressed = nextHeld && !s_previousNext;
		s_previousToggle = toggleHeld;
		s_previousNext = nextHeld;
		if (!s_capable) {
			if (togglePressed || nextPressed) {
				PlayOneShotVol("Data\\Sound\\fx\\obj\\obj_radioknobturn_off.wav", 0.6f);
				return "The radio is dead.";
			}
			return nullptr;
		}
		if (togglePressed) return TogglePower();
		if (nextPressed) return NextStation();
		return nullptr;
	}

	void UpdateInactive(float dt)
	{
		if (!s_stopPending) return;
		s_stopElapsed += dt;
		s_stopRetry -= dt;
		if (s_stopRetry > 0) return;
		s_stopRetry = 0.10f;
		SetEnabled(false);
		if (!Enabled()) {
			s_stopPending = false;
			Log("radio: deferred car exit stop completed");
		}
		else if (s_stopElapsed >= 1.0f) {
			s_stopPending = false;
			Log("radio: deferred car exit stop timed out");
		}
	}
}
