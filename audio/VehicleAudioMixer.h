#pragma once

#include "VehicleAudioProfile.h"

namespace VehicleAudio
{
	constexpr int kSlotsPerBank = 2;
	constexpr int kMixedBanks = 4;						//engine off/on and exhaust off/on
	constexpr int kMaxVoices = kSlotsPerBank * kMixedBanks;
	constexpr float kNodeDwellSeconds = 0.15f;
	constexpr float kHysteresisFraction = 0.20f;
	constexpr float kHysteresisMaxRPM = 400.0f;
	constexpr float kPauseFadeSeconds = 0.05f;
	constexpr float kPostDriveFadeSeconds = 0.35f;
	constexpr float kCutFadeSeconds = 0.15f;
	constexpr float kEntryRampSeconds = 0.04f;
	constexpr float kSwapFadeSeconds = 0.06f;
	constexpr float kMinSwapFadeSeconds = 0.02f;
	constexpr float kMinFadeUpdates = 3.0f;
	constexpr float kMaxFadeStep = 1.0f / kMinFadeUpdates;
	constexpr float kMaxLoadStep = 0.25f;
	constexpr float kMaxSwapWaitSeconds = 1.5f;
	constexpr float kRpmTrendSeconds = 0.25f;
	constexpr float kShiftTargetFollowTau = 0.04f;
	constexpr float kShiftSettleStart = 0.65f;
	constexpr float kShiftSettleEnd = 0.85f;
	constexpr float kMinimumGlideSpan = 0.20f;
	constexpr float kRepresentabilityFloor = 0.01f;
	constexpr float kRetainedTimeoutMin = 1.0f;
	constexpr float kRetainedTimeoutMax = 15.0f;
	constexpr float kRetainedTimeoutPad = 0.5f;
	constexpr float kStartupHandoffSeconds = 0.45f;

	enum TransientID
	{
		kTransient_Lifecycle,
		kTransient_Shift,
		kTransient_Aux,
		kTransient_Count
	};

	enum SessionState
	{
		kState_Stopped,
		kState_Cranking,
		kState_Running,
		kState_PostDriveFade,
		kState_ShutdownWait
	};

	enum RetainedState
	{
		kRetained_Idle,
		kRetained_PendingStart,
		kRetained_ObservedPlaying,
		kRetained_Done
	};

	enum ShiftKind
	{
		kShift_None,
		kShift_Up,
		kShift_Down,
		kShift_Reversal
	};

	struct Voice
	{
		const char* path = nullptr;		//owned by the selected profile, stable while it is selected
		float gain = 0;
		float speed = 1.0f;
		bool active = false;
		bool force = false;				//lifecycle endpoint, bypass the backend dead-bands
	};

	//a request with a null path means the profile has no asset and the caller may use its legacy sound
	struct TransientRequest
	{
		const char* path = nullptr;
		float gain = 1.0f;
		bool valid = false;
		bool retain = false;
		ShiftKind shift = kShift_None;
	};

	struct Controls
	{
		float dt = 0;
		float rpm = 0;
		float throttle = 0;
		float torqueNorm = 0;
		float clutch = 1.0f;
		float shiftProgress = 1.0f;
		float shiftTargetRPM = 0;
		float shiftTorqueScale = 1.0f;
		bool shiftStarted = false;
		bool shiftIsReversal = false;
		bool shiftActive = false;
		bool shiftTargetValid = false;
		int gear = 1;
		int pendingGear = 1;
		int sourceGear = 1;
		float shiftDuration = 0;
		bool paused = false;
		bool rpmValid = true;			//false while only lifecycle state advances, holds the smoothers
		bool retainedPlaying = false;
		unsigned playingMask = 0; //bit per router slot once engine reports IsPlaying
		bool gateByPlaying = false;
	};

	struct ShiftSwap
	{
		int bank = 0;
		float fromRPM = 0;
		float toRPM = 0;
		float ratio = 0;
		float phase = 0;
	};

	struct Frame
	{
		Voice voices[kMaxVoices];
		TransientRequest transients[kTransient_Count];
		ShiftSwap shiftSwaps[kMixedBanks];
		int shiftSwapCount = 0;
		float retainedGain = 1.0f;
		bool retainedGainValid = false;
		bool releaseRetained = false;
		bool sessionFinished = false;
		bool sessionFallbackRequested = false;
	};

	float DbToLinear(float db);
	float CurveWeight(CurveID curve, float t);
	float NarrowBlend(float t, float width);
	float ComputeLoad(float throttle, float torqueNorm, float clutch);
	void LoadBlend(CurveID curve, float load, bool hasOff, bool hasOn, bool useOnLoadFallback,
		float width, float& offWeight, float& onWeight);
	float MapSourceRPM(const Profile& profile, float rpm);
	float ShiftAttenuation(float elapsed, float duration, float minGain, float attack, float release);
	float PitchRatio(float rpm, float referenceRPM, float minimum, float maximum);
	float SmoothTowards(float current, float target, float tau, float dt);
	float IdleBoostGain(const Profile& profile, float physicalRPM);
	void SelectInterval(const std::vector<RpmNode>& nodes, float rpm, int& lower, int& upper, float& blend);

	class Mixer
	{
	public:
		void Begin(const Profile* profile, bool exhaustEnabled, bool cranking = false,
			bool playStartSample = true);
		void NotifyEngineRunning();
		void Update(const Controls& controls, Frame& frame);
		void RequestStop();
		void NotifyCut();
		void Reset();

		SessionState State() const { return m_state; }
		bool FadingOut() const { return m_state == kState_PostDriveFade; }
		bool Active() const { return m_profile != nullptr; }
		float SmoothedRPM() const { return m_rpm; }
		float SmoothedLoad() const { return m_load; }
		float PhysicalRPM() const { return m_physicalRPM; }
		float RawLoad() const { return m_rawLoad; }
		float FilteredLoad() const { return m_filteredLoad; }
		float ShiftProgress() const { return m_authoritativeShiftProgress; }
		bool ShiftTargetReady() const { return m_shiftTargetReady; }
		bool ShiftTargetUnavailable() const { return m_shiftTargetUnavailable; }
		float ShiftDestinationRPM() const { return m_shiftDestinationRPM; }
		float ShiftEntryRPM() const { return m_shiftEntryRPM; }
		int ShiftClamps() const { return m_shiftClamps; }
		float CentsPerSecond() const { return m_centsPerSecond; }
		float ShiftGain() const { return m_shiftGain; }
		int IntervalChanges() const { return m_intervalChanges; }
		int NodeSwaps() const { return m_nodeSwaps; }
		float VoiceSpeed(int slot) const { return slot >= 0 && slot < kMaxVoices ? m_lastSpeed[slot] : 0; }
		const Profile* Selected() const { return m_profile; }

	private:
		struct BankState
		{
			int slotNode[kSlotsPerBank] = { -1, -1 };
			float slotRamp[kSlotsPerBank] = { 0, 0 };
			float slotLevel[kSlotsPerBank] = { 0, 0 };		//switch mode, the primary rises and the other falls
			int primary = -1;
			int lower = -1;
			int upper = -1;
			int candidateLower = -1;
			int candidateUpper = -1;
			float dwell = 0;
			float swapFadeSeconds = kSwapFadeSeconds;
			float swapWait = 0;
			float loadWeight = 0;
			bool swapBlocked = false;
		};

		void UpdateBank(int bank, BankID id, float bankGain, float layerGain, Frame& frame);
		void CommitInterval(BankState& state, int lower, int upper);
		bool StartSwitchFade(BankState& state, int wanted, float fadeSeconds);
		bool PathPlaying(const char* path) const;
		float ShiftSwapFadeSeconds() const;
		void AssignVoiceSlots(Frame& frame);
		float ShiftPlannedRPM(float phase) const;
		bool RequestTransient(Frame& frame, TransientID slot, const char* path, float gain, bool retain, ShiftKind shift);
		void UpdateRetained(const Controls& controls, Frame& frame);
		void UpdateStartupHandoff(Frame& frame);
		float LifecycleGain() const;

		const Profile* m_profile = nullptr;
		BankState m_banks[kMixedBanks];
		SessionState m_state = kState_Stopped;
		RetainedState m_retained = kRetained_Idle;
		bool m_exhaust = false;
		bool m_engineVoicesCut = false;
		bool m_startPending = false;
		bool m_startupHandoff = false;
		bool m_seeded = false;
		float m_dt = 0;
		float m_rpm = 0;
		float m_rpmTrend = 0;
		float m_load = 0;
		float m_physicalRPM = 0;
		float m_mappedPhysicalRPM = 0;
		float m_rawLoad = 0;
		float m_filteredLoad = 0;
		float m_authoritativeShiftProgress = 1.0f;
		float m_rawShiftTargetRPM = 0;
		float m_centsPerSecond = 0;
		float m_shiftEntryRPM = 0;
		float m_shiftDestinationRPM = 0;		//mapped followed target, 0.04s live tracking
		float m_shiftReadyPhase = 0;
		float m_shiftDuration = 0;
		bool m_shiftCaptured = false;
		bool m_shiftTargetReady = false;
		bool m_shiftTargetUnavailable = false;
		bool m_shiftWasActive = false;
		bool m_shiftReversal = false;
		bool m_shiftFinishing = false;
		int m_shiftClamps = 0;
		float m_shiftGain = 1.0f;
		float m_fade = 1.0f;
		float m_cutFade = 1.0f;
		float m_pauseGain = 1.0f;
		float m_retainedTimer = 0;
		float m_retainedTimeout = 0;
		float m_startupHandoffTimer = 0;
		float m_engineEntryGain = 1.0f;
		float m_lastSpeed[kMaxVoices] = {};
		const char* m_emittedPath[kMaxVoices] = {};
		float m_emittedSpeed[kMaxVoices] = {};
		unsigned m_playingMask = 0;
		bool m_gateByPlaying = false;
		unsigned m_rng = 1u;
		int m_intervalChanges = 0;
		int m_nodeSwaps = 0;
	};
}
