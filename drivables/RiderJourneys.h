#pragma once
#include "DriveActions.h"
#include "EncounterRefusals.h"

class TESObjectREFR;
class TESForm;
namespace Drivables { struct Config; }

namespace Drivables::RiderJourneys
{
	void Update(float dt);
	void Reset();
	void BeforeSave();
	bool Owns(unsigned vehicle);
	bool OwnsPair(unsigned vehicle, unsigned rider);
	bool MayBoard(unsigned vehicle, unsigned rider, unsigned source);
	unsigned RideOf(unsigned rider);
	unsigned RiderOf(unsigned vehicle);
	//the rides of the trips ridden now, the count written
	UInt32 Riding(UInt32* out, UInt32 max);
	//the trip ride on this vehicle has stood still in the saddle long enough to stand for anyone who meets it
	bool Stood(unsigned vehicle);
	unsigned AliveFor(unsigned quest);
	void Census(UInt32& riding, UInt32& parked, UInt32& total);
	//the director's journeys have room: a free journey slot, few enough riders loaded near the player and the ordinary
	//traffic budget, why names the cap that is full
	bool Room(const char** why);
	//kind says whether a refusal holds for now, until the player moves on, or for the session
	//the last Spawn was refused because the rider and the people at its start or its stops would fight
	bool ResidentsRefused();
	//a journey is one rider who parks and walks at each stop: a bicycle, a motorcycle or a horse carries one
	bool Takes(TESForm* vehicleBase);
	//a start asked for by name: this trip from this end's stop, or this far along its road, below zero that far short of its end, wherever the player stands or looks
	struct Start {
		unsigned trip = 0, direction = 0;
		float along = 0;
	};
	bool Spawn(unsigned quest, TESForm* vehicleBase, TESForm* riderBase, bool development, unsigned& rider, const char** error = nullptr,
		EncounterRefusals::Kind* kind = nullptr, const Start* start = nullptr);
	void Ended(unsigned vehicle, unsigned rider, unsigned reason);
	//cruise: the ride's own pace in m/s
	DriveActions Controls(TESObjectREFR* vehicle, const Config& config, float heading, float speed, float dt, bool held, float cruise = 4);
}
