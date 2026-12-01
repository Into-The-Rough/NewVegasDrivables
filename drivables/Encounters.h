#pragma once
//record driven spawner: a DrvEncounters form list of quests, each quest's
//conditions gate it and its script variables carry the pools and numbers
class TESQuest;
namespace Drivables
{
	namespace Encounters
	{
		void Init();
		void Update(float dt);
		void OnWorldReset();
		//fires the quest's template now, cooldown and conditions ignored, caps kept,
		//returns the leader's driver refID or 0 with *outError set
		UInt32 Start(TESQuest* quest, const char** outError);
		UInt32 Alive(TESQuest* quest);
		//an adoption quest whose squads come from HuntSquads has a new one, false while the quest is not running yet
		bool NewSquad(UInt32 questID);
		//a tracked leader died, a hostile quest is defeated and a surviving hull becomes the player's
		void NoteLeaderDead(UInt32 questID, UInt32 vehID, bool hullAlive);
	}
}
