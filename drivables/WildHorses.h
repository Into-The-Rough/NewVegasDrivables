#pragma once

#include "HorseExperiencePolicy.h"
class Actor;
struct NVSESerializationInterface;

namespace Drivables::WildHorses
{
	void Bind(unsigned char modIndex);
	void Update(float dt, bool gameplay, bool placements);
	bool Untamed(unsigned refID);
	bool CanTame(unsigned refID);
	bool Activate(Actor* horse);
	void FinishTaming(unsigned refID, bool completed);
	bool Traits(unsigned refID, HorseExperiencePolicy::State& result);
	const char* Name(unsigned refID);
	void Died(unsigned refID);
	void Forget(unsigned refID);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void PrepareLoad();
	void ClearPersistent(bool loadingSave);
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
}
