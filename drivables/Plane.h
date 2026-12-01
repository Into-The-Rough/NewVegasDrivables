#pragma once
#include "../dynamics/PlaneDynamics.h"
#include "../dynamics/PlaneCrash.h"
#include "PlaneHUDPolicy.h"
#include <cstdint>
class TESObjectREFR;
class NiAVObject;
struct NVSESerializationInterface;
namespace Drivables {
	struct DriveActions;
	namespace Plane {
		bool AimHeld();
		bool FreeLook();
		bool ManualAerobatics();
		bool FixedGear();
		void Begin(UInt32 refID);
		bool ResumeEngine(UInt32 refID, bool& running, float& starting);
		void Controls(float dt, DriveActions& actions, float mouseRight, float mouseUp);
		void ReportContact(UInt32 refID, std::uintptr_t body, float speed);
		PlaneCrash::Result Step(TESObjectREFR* vehicle, float dt, float brake);
		void PresentParked(UInt32 refID, NiAVObject* root);
		const PlaneDynamics::State* Get(UInt32 refID);
		PlaneHUD::Telemetry ReadHUD(UInt32 refID);
		const char* Guidance(UInt32 refID);
		const char* Navigation(UInt32 refID);
		float HeightAboveGround(UInt32 refID);
		float CameraRoll(UInt32 refID);
		bool Crashed(UInt32 refID);
		bool EnginesFailed(UInt32 refID);
		unsigned EngineCount(UInt32 refID);
		void Reset();
		void Save(NVSESerializationInterface* ser);
		void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	}
}
