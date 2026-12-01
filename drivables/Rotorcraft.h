#pragma once

#include "dynamics/RotorDynamics.h"

struct NVSESerializationInterface;
class NiAVObject;

namespace Drivables
{
	namespace Rotorcraft
	{
		void Begin(UInt32 hullID);
		void PrepareResume(UInt32 hullID);
		bool ResumeEngine(UInt32 hullID, bool& running, float& starting);
		RotorDynamics::Output Get(UInt32 hullID);
		//the rotor's audio load, climb or planar demand, 0 for a hull without a rotor
		float AudioLoad(UInt32 hullID);
		//how hard the airframe is banked, 0 to 1, feeds the slap layer
		void SetBank(UInt32 hullID, float bank);
		bool ConsumeNacelleSound(UInt32 hullID);
		void RestoreParkedNacelles(UInt32 hullID, NiAVObject* root);
		void Update(float dt);
		void Reset();
		void Save(NVSESerializationInterface* ser);
		void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	}
}
