#pragma once

class PlayerCharacter;
struct NVSESerializationInterface;

//what an ended traffic ride leaves behind: wrecks, bodies and the rider's vehicle stay
//while the player is near and go out of view once the player has been away long enough,
//riders that only rode off retire as soon as they are far and unseen

namespace Drivables::TrafficLeftovers
{
	constexpr unsigned kRecordType = 'DTLO';
	//an abandoned ride is one its rider gave up on, cleared like a retiree once unseen past the despawn distance or 5,000 units
	enum Kind : UInt8 {
		kLeftover = 0,
		kRetiree = 1,
		kAbandoned = 2
	};
	//partner is the rider of a vehicle entry or the ride of a rider entry, removing, its clock, urgent and blocking are never saved
	struct Entry {
		UInt32 refID;
		UInt8 kind;
		UInt8 vehicle;
		double lastNear;
		UInt32 partner = 0;
		bool removing = false;
		double removingSince = 0;
		//restored from a save or hurried by a full list, goes the moment it is unseen however near
		bool urgent = false;
		//caught blocking traffic, goes the moment it is unseen once the player is not beside it
		bool blocking = false;
		//the session clock when its rider's trip let the pair go, never saved
		double letGo = -1.0e9;
	};

	void Configure(float awayDays);
	void Add(UInt32 refID, Kind kind, bool vehicle, UInt32 partner = 0);
	//the ride a leftover rider came with, 0 for vehicles and unknown refs
	UInt32 RideOf(UInt32 riderID);
	bool Tracks(UInt32 refID);
	//the rides or the riders on the books that are not on their way out, each with its partner
	UInt32 List(bool vehicles, UInt32* ids, UInt32* partners, UInt32 capacity);
	//a leftover standing in traffic's way is cleared as soon as it is unseen and the player is not beside it, wrecks and bodies from deaths keep their days
	void NoteBlocking(UInt32 refID);
	//a tracked ref its trip has just let go keeps a while to be ridden off before it may clear
	void LetGo(UInt32 refID);
	//a tracked ref due to go the moment it is unseen, or already on its way out
	bool Clearing(UInt32 refID);
	void Update(PlayerCharacter* pc, float dt, float nearDistance);
	void Clear();
	//drops the entry for a refid and every partner link to it
	void Forget(UInt32 refID);
	//live rides do not resume after a load, they are written as retirees beside the ledger
	void Save(NVSESerializationInterface* ser, const Entry* live, UInt32 liveCount);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	double Now();
}
