#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "drivables/DriveState.h"
#include "drivables/QuestVars.h"
#include "drivables/Log.h"

namespace Drivables::DriveState {
	constexpr float kPeriod = 1.0f;

	enum Var {
		vKind,
		vAirborne,
		vAltitude,
		vSpeed,
		vRide,
		kVarCount
	};

	static const char* kVarNames[kVarCount] = {"iRideKind", "iAirborne", "fAltitude", "fSpeed", "rRide"};

	static TESQuest* s_quest;
	static bool s_resolved;
	static SInt32 s_var[kVarCount];
	static Sample s_last;
	static float s_timer;
	static bool s_force = true;

	static void Resolve()
	{
		if (s_resolved) return;
		s_resolved = true;
		s_quest = QuestVars::Find("DrvState");
		if (!s_quest) {
			Log("drive state: no DrvState quest, nothing published");
			return;
		}
		UInt32 found = 0;
		for (UInt32 i = 0; i < kVarCount; i++) {
			s_var[i] = QuestVars::Index(s_quest, kVarNames[i]);
			if (s_var[i] >= 0) found++;
		}
		Log("drive state: DrvState quest %08X declares %u of %u variables", s_quest->refID, found, kVarCount);
	}

	void Update(const Sample& sample, float dt)
	{
		Resolve();
		if (!s_quest) return;
		if (std::isfinite(dt) && dt > 0) s_timer -= dt;
		bool changed = sample.kind != s_last.kind || sample.rideID != s_last.rideID
			|| sample.airborne != s_last.airborne;
		if (!changed && !s_force && s_timer > 0) return;
		if (!QuestVars::Running(s_quest)) return;
		s_timer = kPeriod;
		s_force = false;
		s_last = sample;
		QuestVars::SetNum(s_quest, s_var[vKind], sample.kind);
		QuestVars::SetNum(s_quest, s_var[vAirborne], sample.airborne ? 1 : 0);
		QuestVars::SetNum(s_quest, s_var[vAltitude], std::isfinite(sample.altitude) ? sample.altitude : 0);
		QuestVars::SetNum(s_quest, s_var[vSpeed], std::isfinite(sample.speed) ? sample.speed : 0);
		QuestVars::SetRef(s_quest, s_var[vRide], sample.rideID);
		if (changed)
			Log("drive state: kind %d ride %08X airborne %u", sample.kind, sample.rideID, sample.airborne ? 1u : 0u);
	}

	void Init()
	{
		s_resolved = false;
		s_quest = nullptr;
		s_last = Sample();
		s_force = true;
	}

	void OnPostLoad()
	{
		s_resolved = false;
		s_force = true;
	}
}
