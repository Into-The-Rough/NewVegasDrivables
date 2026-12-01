#pragma once

#include "VehicleAudioMixer.h"

namespace VehicleAudio
{
	struct SessionInput
	{
		float dt = 0;
		float rpm = 0;
		float throttle = 0;
		float torqueNorm = 0;
		float clutch = 1.0f;
		float shiftDuration = 0;
		float shiftProgress = 1.0f;
		float shiftTargetRPM = 0;
		float shiftTorqueScale = 1.0f;
		int gear = 1;
		int pendingGear = 1;
		int sourceGear = 1;
		unsigned int shiftReason = 0;
		bool shiftStarted = false;
		bool shiftIsReversal = false;
		bool shiftActive = false;
		bool shiftTargetValid = false;
		bool handoverLatch = false;
	};

	void SetLogger(void (*sink)(const char* message));
	//a profile sample's request flags, with the game's ogg flag when its ogg twin is on disk
	unsigned SampleFlags(const char* path, unsigned flags);
	bool LoadRegistry(const char* iniPath);
	bool HasRegistry();
	int ProfileCount();
	const Profile* LookupProfile(const char* profileId);

	bool Select(const char* profileId);
	void ClearSelection();
	bool Selected();

	//stops every handle a previous session still owns before the new one acquires anything
	bool Begin(bool exhaustEnabled, bool cranking = false, bool playStartSample = true);
	void NotifyEngineRunning();
	bool Cranking();
	bool SelectedHasStartSample();
	bool SelectedHasShutdownSample();
	void Update(const SessionInput& input, ShiftKind* legacyShift);
	void UpdatePaused(float dt);
	void UpdateInactive(float dt);
	void NotifyCut();
	void RequestStop();
	void HardStop();

	bool Running();
	bool FadingOut();
	bool Degraded();
	bool Owning();
	int ActiveVoices();
	int PeakVoices();
	unsigned Submissions();
	unsigned Failures();
	unsigned Acquisitions();
	unsigned AudibleCuts();		//loop voices stopped while their last gain was audible
	unsigned AudibleStarts();	//loop voices whose first gain was already audible
	unsigned Drains();			//audible loops zeroed and stopped a frame later
	float SmoothedRPM();
	float SmoothedLoad();
	float ShiftGain();
	float PhysicalRPM();
	float RawLoad();
	float FilteredLoad();
	float ShiftProgress();
	float CentsPerSecond();
	int IntervalChanges();
	int NodeSwaps();
	void SpeedRange(float& lowest, float& highest);
	void ResetTelemetry();
}
