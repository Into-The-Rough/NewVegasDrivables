#pragma once

struct NiVector3;

//real NPCs standing in for the spectators the player walks up to
namespace Drivables::CrowdActors
{
	bool Ready();
	UInt32 Spawn(unsigned variant, const NiVector3& position, float heading);
	//alive, loaded and not taken over by combat or a ragdoll
	bool Standing(UInt32 refID);
	bool Dead(UInt32 refID);
	void Retire(UInt32 refID);
	//keeps the live stand-ins cheering and retires any spectator actor nobody tracks
	void Update(float dt, const UInt32* live, const unsigned* variants, unsigned count);
	void Clear();
}
