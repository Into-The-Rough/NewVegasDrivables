#pragma once
#include <vector>

struct NVSESerializationInterface;

//karma hunt squads placed under an enable parent, the Fallout 3 hit squads in Tale of Two Wastelands.
//DrivablesTraffic.ini [HuntSquads] names quest=leader npc bases. a leader found enabled and alive near the player
//is a new squad for its adoption quest: the leader, then the other children of the leader's enable parent
namespace Drivables::HuntSquads {
	constexpr unsigned kRecordType = 'DHSQ';
	constexpr unsigned kMaxSquad = 8;
	constexpr float kSquadReach = 6000.0f;

	void ReadSettings(const char* path);
	void Update(float dt);
	//the quest's riders come from here, and it adopts during the arrival grace its squads appear in
	bool Owns(unsigned questID);
	//the quest's current squad, leader first, empty until one has arrived
	const std::vector<unsigned>& Squad(unsigned questID);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
