#pragma once

#include "VehicleAudioMixer.h"

namespace VehicleAudio
{
	constexpr int kMaxSlots = kMaxVoices + kTransient_Count;
	constexpr int kDrainSlots = kMaxVoices * 2;
	constexpr int kDeviceSlots = kMaxSlots + kDrainSlots;
	constexpr float kGainDeadbandRatio = 1.0593f;	//0.5 dB
	constexpr float kSpeedDeadband = 0.01f;			//matches the manager's 0.01 frame-frequency threshold
	constexpr float kMuteThreshold = 0.0001f;
	constexpr float kAudibleCutGain = 0.02f;
	constexpr float kDrainSeconds = 0.08f; //silent hold before DirectSound Stop
	constexpr float kArrivalRampSeconds = 0.04f;
	constexpr float kAcquireRetryFastSeconds = 0.25f;
	constexpr float kAcquireRetrySlowSeconds = 2.5f;
	constexpr float kAcquireRetryMaxSeconds = 5.0f;

	//the router owns policy only, the device supplies the engine calls and the harness a fake
	struct AudioDevice
	{
		void* context = nullptr;
		bool (*acquire)(void* context, int slot, const char* path, bool loop) = nullptr;
		void (*play)(void* context, int slot) = nullptr;
		void (*stop)(void* context, int slot) = nullptr;
		void (*setGain)(void* context, int slot, float gain) = nullptr;
		void (*setSpeed)(void* context, int slot, float speed) = nullptr;
		bool (*isPlaying)(void* context, int slot) = nullptr;
		void (*move)(void* context, int from, int to) = nullptr;		//hands a live voice to another slot
	};

	bool ShouldSubmitGain(float last, float next, bool force, bool first);
	bool ShouldSubmitSpeed(float last, float next, bool force, bool first);

	class VoiceRouter
	{
	public:
		void Configure(const AudioDevice& device);
		//settleDrains false leaves drain timing to a caller that settles once a frame
		void Apply(const Frame& frame, float loopGain = 1.0f, float dt = kDrainSeconds, bool settleDrains = true);
		void StopAll();
		void ReleaseAll();
		void SettleDrains(float dt = kDrainSeconds);
		void RefreshPlaying();
		unsigned PlayingMask() const;
		bool RetainedPlaying();

		int ActiveVoices() const;
		int PeakVoices() const { return m_peakVoices; }
		unsigned Submissions() const { return m_submissions; }
		unsigned Acquisitions() const { return m_acquisitions; }
		unsigned Failures() const { return m_failures; }
		unsigned ContinuousFailures() const { return m_continuousFailures; }
		const char* LastFailedPath() const { return m_lastFailedPath; }
		unsigned AudibleCuts() const { return m_audibleCuts; }
		unsigned AudibleStarts() const { return m_audibleStarts; }
		unsigned Drains() const { return m_drains; }
		int PendingDrains() const;
		void ResetCounters();

	private:
		struct Slot
		{
			const char* path = nullptr;
			const char* failedPath = nullptr;
			float lastGain = 0;
			float lastSpeed = 1.0f;
			float silentSeconds = 0;
			float arrivalRamp = 1.0f;
			float retryCooldown = 0;
			unsigned char retryStage = 0;
			bool live = false;
			bool fresh = false;
			bool wasAudible = false;
			bool playingObserved = false;
			bool speedConfirmed = false;
		};

		struct Drain
		{
			bool live = false;
			bool settled = false;
			float elapsed = 0;
		};

		void Release(int slot);
		void Stop(int slot, float lastGain);

		AudioDevice m_device;
		float m_loopGain = 1.0f;
		Slot m_slots[kMaxSlots];
		Drain m_drainSlots[kDrainSlots];
		const char* m_lastFailedPath = nullptr;
		int m_retainedSlot = -1;
		int m_peakVoices = 0;
		unsigned m_submissions = 0;
		unsigned m_acquisitions = 0;
		unsigned m_failures = 0;
		unsigned m_continuousFailures = 0;
		unsigned m_audibleCuts = 0;
		unsigned m_audibleStarts = 0;
		unsigned m_drains = 0;
	};
}
