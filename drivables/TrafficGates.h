#pragma once

struct NVSESerializationInterface;

//when timed traffic may spawn or retire: a saved start latch that holds the Mojave until
//the player has left Doc Mitchell's and Goodsprings, plus holds for VATS, the killcam,
//sleeping and the first moments after arriving somewhere

namespace Drivables::TrafficGates
{
	constexpr unsigned kRecordType = 'DTGT';
	void Update(float dt);
	//timed spawns wait, why names the gate that holds them, grace the seconds left of an arrival hold and 0 for any other
	bool SpawnHeld(const char** why, float* grace = nullptr);
	//adoption mounts people already placed, squads that appear as the player arrives skip the arrival grace
	bool AdoptionHeld(bool squadArrivesWithPlayer);
	//riders on the road keep their state, nothing is retired
	bool DespawnHeld();
	bool Unlocked();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
