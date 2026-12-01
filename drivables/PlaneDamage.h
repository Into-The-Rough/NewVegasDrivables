#pragma once
#include "../dynamics/PlaneSpec.h"
class TESObjectREFR;
struct NVSESerializationInterface;
namespace BumperContact { struct Contact; }
namespace Drivables::BodyDeformation { struct Shot; }

namespace Drivables::PlaneDamage
{
	void Track(unsigned id);
	void QueueContact(const BumperContact::Contact& contact,unsigned side,float speed);
	void QueueShot(const BodyDeformation::Shot& shot);
	unsigned Missing(unsigned id);
	void Lift(unsigned id,float (&wings)[2]);
	void Engines(unsigned id,float (&damage)[PlaneSpec::kMaxEngines]);
	void Repair(unsigned id);
	void SetEnabled(bool enabled);
	void Update();
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser,unsigned version,unsigned length);
}
