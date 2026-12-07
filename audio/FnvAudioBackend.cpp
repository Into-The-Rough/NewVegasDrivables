#include "FnvAudioBackend.h"

#include "VehicleAudioRouter.h"
#include "StartupTrace.h"
#include "PostLoadFade.h"
#include "SoundSourcePolicy.h"
#include "../drivables/VehicleAddonRegistry.h"
#include "src/NpcEngineAudio.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

namespace Drivables { float CurrentSessionAudioGain(); }

namespace VehicleAudio
{
	namespace
	{
		constexpr unsigned kAddr_BSWin32Audio = 0x11F6D98;
		constexpr unsigned kAddr_AudioGetHandle = 0xAD7480;		//thiscall(audio, handle*, path, flags, 0)
		constexpr unsigned kAddr_SoundPlay = 0xAD8830;
		constexpr unsigned kAddr_SoundStop = 0xAD88F0;
		constexpr unsigned kAddr_SoundIsPlaying = 0xAD8930;
		constexpr unsigned kAddr_SoundSetVolume = 0xAD89E0;
		constexpr unsigned kAddr_SoundSetSpeed = 0xAD8A90;		//queues audio command 0x42, samplingFreq +0x15A
		constexpr unsigned kInvalidHandle = 0xFFFFFFFF;
		constexpr unsigned kLoopFlags = 0x111;
		constexpr unsigned kOneShotFlags = 0x101;

		struct SoundHandle
		{
			unsigned id = kInvalidHandle;
			unsigned char success = 0;		//must stay zero, IsPlaying returns the local state when it is set
			unsigned char pad[3] = {};
			unsigned state = 0;
		};

		static_assert(sizeof(SoundHandle) == 12, "BSSoundHandle is twelve bytes");
		static_assert(offsetof(SoundHandle, id) == 0, "handle id at +0x0");
		static_assert(offsetof(SoundHandle, success) == 4, "handle success byte at +0x4");
		static_assert(offsetof(SoundHandle, state) == 8, "handle local state at +0x8");

		struct Device
		{
			SoundHandle handles[kDeviceSlots];
		};

		Device s_device;
#if DRIVABLES_BUILD_MODE == 0
		struct SlotProbe {
			bool loop = false;
			bool playQueued = false;
			bool observedPlaying = false;
			bool wasAudible = false;
			bool prematureAudible = false;
			bool dropped = false;
			DWORD playTick = 0;
			DWORD lastAudibleTick = 0;
			float lastGain = 0;
		};

		struct FaultStats {
			unsigned loopAcquires = 0;
			unsigned loadsObserved = 0;
			unsigned loadMsTotal = 0;
			unsigned loadMsMax = 0;
			unsigned loadsOver60ms = 0;
			unsigned neverPlayed = 0;
			unsigned lateArrivals = 0;
			unsigned earlyStops = 0;
			unsigned minStopDelayMs = 0xFFFFFFFFu;
			unsigned gapFrames = 0;
			unsigned gapMs = 0;
			unsigned maxGapStreakMs = 0;
			unsigned curGapStreakMs = 0;
			unsigned partialDropFrames = 0;
			unsigned spontaneousDrops = 0;
			float logTimer = 0;
		};

		SlotProbe s_probes[kDeviceSlots];
		FaultStats s_faults;
#endif
		ParseResult s_registry;
		Mixer s_mixer;
		VoiceRouter s_router;
		const Profile* s_selected = nullptr;
		void (*s_log)(const char*) = nullptr;
		bool s_registryLoaded = false;
		bool s_shiftWasActive = false;
		bool s_shiftTargetSeen = false;
		bool s_shiftTargetLost = false;
		bool s_shiftTargetUnavailableLogged = false;
		int s_shiftStartSwaps = 0;
		int s_shiftStartClamps = 0;
		//whether a sample path has an ogg twin on disk, asked once a path for the loaded registry
		std::unordered_map<std::string, bool> s_oggTwins;

		void Log(const char* format, ...)
		{
			if (!s_log) return;
			char buffer[512];
			va_list args;
			va_start(args, format);
			vsnprintf(buffer, sizeof(buffer), format, args);
			va_end(args);
			s_log(buffer);
		}

		void LogLifecycleRequest(const Frame& frame)
		{
			if (frame.releaseRetained) StartupTrace::Mark("mixer releases retained lifecycle sound");
			const TransientRequest& request = frame.transients[kTransient_Lifecycle];
			if (!request.valid) return;
			const char* edge = s_mixer.State() == kState_Cranking ? "startup"
																  : (s_mixer.State() == kState_ShutdownWait ? "shutdown" : "unknown");
			Log("audio: lifecycle %s queued (%s)", edge,
				request.path ? request.path : "missing sample");
		}

		bool OggOnDisk(const char* path)
		{
			auto known = s_oggTwins.find(path);
			if (known != s_oggTwins.end()) return known->second;
			char twin[MAX_PATH], file[MAX_PATH];
			bool present = false;
			if (SoundSourcePolicy::OggTwin(path, twin, sizeof(twin)) && GetModuleFileNameA(nullptr, file, MAX_PATH)) {
				if (char* slash = strrchr(file, '\\')) slash[1] = '\0';
				if (!strcat_s(file, twin)) {
					DWORD attributes = GetFileAttributesA(file);
					present = attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
				}
			}
			if (present) Log("audio: ogg source %s", twin);
			s_oggTwins.emplace(path, present);
			return present;
		}

		bool DeviceIsPlaying(void* context, int slot);

#if DRIVABLES_BUILD_MODE == 0
		void ResetFaultProbe()
		{
			for (int slot = 0; slot < kDeviceSlots; slot++) s_probes[slot] = SlotProbe();
			s_faults = FaultStats();
		}

		bool RefreshPlaying(int slot)
		{
			SlotProbe& probe = s_probes[slot];
			if (!probe.loop || s_device.handles[slot].id == kInvalidHandle) return false;
			bool playing = DeviceIsPlaying(&s_device, slot);
			if (playing && !probe.observedPlaying) {
				probe.observedPlaying = true;
				s_faults.loadsObserved++;
				unsigned ms = probe.playQueued ? (unsigned)(GetTickCount() - probe.playTick) : 0;
				s_faults.loadMsTotal += ms;
				if (ms > s_faults.loadMsMax) s_faults.loadMsMax = ms;
				if (ms >= 60u) s_faults.loadsOver60ms++;
			}
			return playing;
		}

		void LogFaultProbe(const char* tag)
		{
			if (!s_faults.loopAcquires) return;
			unsigned avg = s_faults.loadsObserved ? s_faults.loadMsTotal / s_faults.loadsObserved : 0;
			unsigned minStop = s_faults.minStopDelayMs == 0xFFFFFFFFu ? 0 : s_faults.minStopDelayMs;
			Log("audio-probe: %s acquires %u observed %u load-ms avg %u max %u (>=60ms %u) never-played %u late-arrivals %u early-stops %u (min %ums) gaps %uf/%ums (max-streak %ums) partial-drop %uf spontaneous-drops %u",
				tag, s_faults.loopAcquires, s_faults.loadsObserved, avg, s_faults.loadMsMax,
				s_faults.loadsOver60ms, s_faults.neverPlayed, s_faults.lateArrivals,
				s_faults.earlyStops, minStop, s_faults.gapFrames, s_faults.gapMs,
				s_faults.maxGapStreakMs, s_faults.partialDropFrames, s_faults.spontaneousDrops);
		}

		void PollFaultProbe(float dt, bool running)
		{
			unsigned audibleWanted = 0, audiblePlaying = 0;
			for (int slot = 0; slot < kDeviceSlots; slot++) {
				SlotProbe& probe = s_probes[slot];
				if (!probe.loop || s_device.handles[slot].id == kInvalidHandle) continue;
				bool playing = RefreshPlaying(slot);
				if (!playing && probe.observedPlaying && slot < kMaxVoices && !probe.dropped) {
					probe.dropped = true;
					s_faults.spontaneousDrops++;
				}
				if (slot < kMaxVoices && probe.lastGain > kAudibleCutGain) {
					audibleWanted++;
					if (playing) audiblePlaying++;
				}
			}
			if (running && audibleWanted > 0) {
				if (audiblePlaying == 0) {
					s_faults.gapFrames++;
					unsigned frameMs = dt > 0 ? (unsigned)(dt * 1000.0f + 0.5f) : 0;
					s_faults.gapMs += frameMs;
					s_faults.curGapStreakMs += frameMs;
					if (s_faults.curGapStreakMs > s_faults.maxGapStreakMs)
						s_faults.maxGapStreakMs = s_faults.curGapStreakMs;
				} else {
					s_faults.curGapStreakMs = 0;
				}
				if (audiblePlaying < audibleWanted) s_faults.partialDropFrames++;
			} else {
				s_faults.curGapStreakMs = 0;
			}
			if (running && dt > 0) {
				s_faults.logTimer += dt;
				if (s_faults.logTimer >= 2.0f) {
					s_faults.logTimer = 0;
					LogFaultProbe("tick");
				}
			}
		}
#endif

		bool DeviceAcquire(void* context, int slot, const char* path, bool loop)
		{
			SoundHandle& handle = ((Device*)context)->handles[slot];
			handle = SoundHandle();
#if DRIVABLES_BUILD_MODE == 0
			s_probes[slot] = SlotProbe();
#endif
			//0xAD7480 takes four stack args and fetches the manager itself, ecx is dead there,
			//so the audio pointer only proves the subsystem is up
			void* audio = *(void**)kAddr_BSWin32Audio;
			if (!audio || !path) return false;
			((void(__thiscall*)(void*, SoundHandle*, const char*, unsigned, void*))kAddr_AudioGetHandle)(
				audio, &handle, path, SampleFlags(path, loop ? kLoopFlags : kOneShotFlags), nullptr);
			StartupTrace::Track(handle.id, path, loop ? "profile loop" : "profile one-shot", 1);
			if (handle.id == kInvalidHandle) return false;
#if DRIVABLES_BUILD_MODE == 0
			if (loop && slot < kMaxVoices) {
				s_probes[slot].loop = true;
				s_faults.loopAcquires++;
			}
#endif
			return true;
		}

		void DevicePlay(void* context, int slot)
		{
			SoundHandle& handle = ((Device*)context)->handles[slot];
			if (handle.id == kInvalidHandle) return;
			bool played = ((bool(__thiscall*)(SoundHandle*, bool))kAddr_SoundPlay)(&handle, false);
			StartupTrace::Event(handle.id, played ? "play queued" : "play rejected");
#if DRIVABLES_BUILD_MODE == 0
			if (s_probes[slot].loop) {
				s_probes[slot].playQueued = true;
				s_probes[slot].playTick = GetTickCount();
			}
#endif
		}

		void DeviceStop(void* context, int slot)
		{
			SoundHandle& handle = ((Device*)context)->handles[slot];
			if (handle.id == kInvalidHandle) return;
#if DRIVABLES_BUILD_MODE == 0
			SlotProbe& probe = s_probes[slot];
			if (probe.loop) {
				RefreshPlaying(slot);
				if (probe.playQueued && !probe.observedPlaying) s_faults.neverPlayed++;
				if (probe.wasAudible) {
					unsigned delay = (unsigned)(GetTickCount() - probe.lastAudibleTick);
					if (delay < s_faults.minStopDelayMs) s_faults.minStopDelayMs = delay;
					if (delay < 50u) s_faults.earlyStops++;
				}
			}
			probe = SlotProbe();
#endif
			((bool(__thiscall*)(SoundHandle*))kAddr_SoundStop)(&handle);
			StartupTrace::Event(handle.id, "stop profile voice", true);
			handle = SoundHandle();
		}

		void DeviceSetGain(void* context, int slot, float gain)
		{
			SoundHandle& handle = ((Device*)context)->handles[slot];
			if (handle.id == kInvalidHandle) return;
			gain *= Drivables::CurrentSessionAudioGain();
			if (gain < 0) gain = 0;
			else if (gain > 1.0f) gain = 1.0f;
#if DRIVABLES_BUILD_MODE == 0
			SlotProbe& probe = s_probes[slot];
			if (probe.loop) {
				probe.lastGain = gain;
				if (gain > kAudibleCutGain) {
					probe.wasAudible = true;
					probe.lastAudibleTick = GetTickCount();
					if (!probe.observedPlaying && !RefreshPlaying(slot) && !probe.prematureAudible) {
						probe.prematureAudible = true;
						s_faults.lateArrivals++;
					}
				}
			}
#endif
			StartupTrace::Gain(handle.id, gain);
			((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(&handle, gain);
		}

		void DeviceSetSpeed(void* context, int slot, float speed)
		{
			SoundHandle& handle = ((Device*)context)->handles[slot];
			if (handle.id == kInvalidHandle) return;
			//the return byte is always zero, the command is fire and forget
			((char(__thiscall*)(SoundHandle*, float))kAddr_SoundSetSpeed)(&handle, speed);
		}

		//a handle is only the voice id plus local state, the engine voice does not move
		void DeviceMove(void* context, int from, int to)
		{
			Device& device = *(Device*)context;
			device.handles[to] = device.handles[from];
			device.handles[from] = SoundHandle();
#if DRIVABLES_BUILD_MODE == 0
			s_probes[to] = s_probes[from];
			s_probes[from] = SlotProbe();
#endif
		}

		bool DeviceIsPlaying(void* context, int slot)
		{
			SoundHandle& handle = ((Device*)context)->handles[slot];
			if (handle.id == kInvalidHandle) return false;
			return ((bool(__thiscall*)(SoundHandle*))kAddr_SoundIsPlaying)(&handle);
		}

		void ConfigureDevice()
		{
			s_oggTwins.clear();
#if DRIVABLES_BUILD_MODE == 0
			ResetFaultProbe();
#endif
			AudioDevice device;
			device.context = &s_device;
			device.acquire = DeviceAcquire;
			device.play = DevicePlay;
			device.stop = DeviceStop;
			device.setGain = DeviceSetGain;
			device.setSpeed = DeviceSetSpeed;
			device.isPlaying = DeviceIsPlaying;
			device.move = DeviceMove;
			s_router.Configure(device);
			for (int slot = 0; slot < kDeviceSlots; slot++) s_device.handles[slot] = SoundHandle();
		}
	}

	unsigned SampleFlags(const char* path, unsigned flags)
	{
		return SoundSourcePolicy::Flags(flags, path && OggOnDisk(path));
	}

	void SetLogger(void (*sink)(const char*))
	{
		s_log = sink;
	}

	bool LoadRegistry(const char* iniPath)
	{
		//voices hold paths owned by the old registry, never replace it under a live session
		HardStop();
		Drivables::NpcEngineAudio::Reset();
		s_registryLoaded = false;
		s_selected = nullptr;
		s_registry = ParseResult();
		if (!ParseProfileFile(iniPath, s_registry))
			Log("audio: no built-in profile registry at %s", iniPath);
		const auto& addons = Drivables::VehicleAddons::AudioProfiles();
		s_registry.profiles.insert(s_registry.profiles.end(), addons.begin(), addons.end());
		for (const Rejection& rejection : s_registry.rejected)
			Log("audio: profile %s rejected (%s%s%s), vehicle stays on legacy audio",
				rejection.profile.c_str(), rejection.reason.c_str(),
				rejection.field.empty() ? "" : " at ", rejection.field.c_str());
		Log("audio: registry loaded, %u profiles, %u rejected, %d unknown keys",
			(unsigned)s_registry.profiles.size(), (unsigned)s_registry.rejected.size(),
			s_registry.unknownKeys);
		s_registryLoaded = true;
		ConfigureDevice();
		return true;
	}

	bool HasRegistry()
	{
		return s_registryLoaded;
	}

	int ProfileCount()
	{
		return (int)s_registry.profiles.size();
	}

	const Profile* LookupProfile(const char* profileId)
	{
		if (!s_registryLoaded || !profileId || !*profileId) return nullptr;
		if (!strncmp(profileId, "drivables:", 10)) profileId += 10;
		return FindProfile(s_registry.profiles, profileId);
	}

	bool Select(const char* profileId)
	{
		s_selected = LookupProfile(profileId);
		if (!s_registryLoaded || !profileId || !*profileId) return false;
		if (!s_selected) {
			Log("audio: profile %s not in the registry, vehicle stays on legacy audio", profileId);
			return false;
		}
		return true;
	}

	void ClearSelection()
	{
		s_selected = nullptr;
	}

	bool Selected()
	{
		return s_selected != nullptr;
	}

	bool Begin(bool exhaustEnabled, bool cranking, bool playStartSample)
	{
		if (!s_selected) return false;
		StartupTrace::Mark(cranking ? "profile begin cranking" : "profile begin running");
		s_router.StopAll();
		s_router.ResetCounters();
#if DRIVABLES_BUILD_MODE == 0
		ResetFaultProbe();
#endif
		s_mixer.Begin(s_selected, exhaustEnabled, cranking, playStartSample);
		s_shiftWasActive = false;
		s_shiftTargetSeen = false;
		s_shiftTargetLost = false;
		s_shiftTargetUnavailableLogged = false;
		s_shiftStartSwaps = 0;
		s_shiftStartClamps = 0;
		Log("audio: session begin, profile %s, %s, exhaust %s, engine nodes %u/%u",
			s_selected->id.c_str(), cranking ? "cranking" : "running", exhaustEnabled ? "on" : "off",
			(unsigned)s_selected->banks[kBank_EngineOff].size(),
			(unsigned)s_selected->banks[kBank_EngineOn].size());
		return true;
	}

	void Update(const SessionInput& input, ShiftKind* legacyShift)
	{
		if (legacyShift) *legacyShift = kShift_None;
		if (!s_mixer.Active()) return;
		s_router.RefreshPlaying();
		Controls controls;
		controls.dt = input.dt;
		controls.rpm = input.rpm;
		controls.throttle = input.throttle;
		controls.torqueNorm = input.torqueNorm;
		controls.clutch = input.clutch;
		controls.shiftProgress = input.shiftProgress;
		controls.shiftTargetRPM = input.shiftTargetRPM;
		controls.shiftTorqueScale = input.shiftTorqueScale;
		controls.shiftStarted = input.shiftStarted;
		controls.shiftIsReversal = input.shiftIsReversal;
		controls.shiftActive = input.shiftActive;
		controls.shiftTargetValid = input.shiftTargetValid;
		controls.gear = input.gear;
		controls.pendingGear = input.pendingGear;
		controls.sourceGear = input.sourceGear;
		controls.shiftDuration = input.shiftDuration;
		controls.retainedPlaying = s_router.RetainedPlaying();
		controls.playingMask = s_router.PlayingMask();
		controls.gateByPlaying = true;
		if (input.shiftStarted) {
			s_shiftTargetSeen = false;
			s_shiftTargetLost = false;
			s_shiftTargetUnavailableLogged = false;
			s_shiftStartSwaps = s_mixer.NodeSwaps();
			s_shiftStartClamps = s_mixer.ShiftClamps();
			Log("audio: shift begin %d->%d reason %u reversal %u active %u progress %.3f rpm %.0f glide",
				input.sourceGear, input.pendingGear, input.shiftReason, input.shiftIsReversal ? 1 : 0,
				input.shiftActive ? 1 : 0, input.shiftProgress, input.rpm);
		}
		bool shiftEnded = s_shiftWasActive && !input.shiftActive;
		Frame frame;
		s_mixer.Update(controls, frame);
		if (!s_shiftTargetSeen && s_mixer.ShiftTargetReady()) {
			s_shiftTargetSeen = true;
			Log("audio: shift target ready progress %.3f raw %.0f mapped %.0f anchor %.0f",
				input.shiftProgress, input.shiftTargetRPM, s_mixer.ShiftDestinationRPM(),
				s_mixer.ShiftEntryRPM());
		}
		else if (s_shiftTargetSeen && !s_shiftTargetLost && input.shiftActive
			&& !input.shiftTargetValid) {
			s_shiftTargetLost = true;
			Log("audio: shift target lost after readiness, holding mapped %.0f",
				s_mixer.ShiftDestinationRPM());
		}
		if (!s_shiftTargetUnavailableLogged && s_mixer.ShiftTargetUnavailable()) {
			s_shiftTargetUnavailableLogged = true;
			Log("audio: shift target unavailable at progress %.3f, using physical RPM", input.shiftProgress);
		}
		for (int index = 0; index < frame.shiftSwapCount; index++)
			Log("audio: shift swap bank %d %.0f->%.0f ratio %.2f progress %.3f audible %.0f",
				frame.shiftSwaps[index].bank, frame.shiftSwaps[index].fromRPM,
				frame.shiftSwaps[index].toRPM, frame.shiftSwaps[index].ratio,
				frame.shiftSwaps[index].phase, s_mixer.SmoothedRPM());
		if (shiftEnded)
			Log("audio: shift end %d->%d progress %.3f physical %.0f audible %.0f load %.3f/%.3f node swaps %d clamped frames %d",
				input.sourceGear, input.gear, input.shiftProgress, input.rpm, s_mixer.SmoothedRPM(),
				s_mixer.RawLoad(), s_mixer.SmoothedLoad(), s_mixer.NodeSwaps() - s_shiftStartSwaps,
				s_mixer.ShiftClamps() - s_shiftStartClamps);
		s_shiftWasActive = input.shiftActive;
		LogLifecycleRequest(frame);
		float loadGain = Drivables::PlayerLoadAudioGain();
		s_router.Apply(frame, loadGain, input.dt, false);
#if DRIVABLES_BUILD_MODE == 0
		PollFaultProbe(input.dt, s_mixer.State() == kState_Running && loadGain > kAudibleCutGain && Drivables::CurrentSessionAudioGain() > kAudibleCutGain);
#endif
		const TransientRequest& shift = frame.transients[kTransient_Shift];
		if (legacyShift && shift.valid && !shift.path) *legacyShift = shift.shift;
		if (frame.sessionFinished) {
			s_router.ReleaseAll();
#if DRIVABLES_BUILD_MODE == 0
			LogFaultProbe("finish");
#endif
			Log("audio: session finished, peak voices %d, submissions %u, failures %u, cuts %u",
				s_router.PeakVoices(), s_router.Submissions(), s_router.Failures(), s_router.AudibleCuts());
		}
	}

	void UpdatePaused(float dt)
	{
		if (!s_mixer.Active()) return;
		s_router.RefreshPlaying();
		Controls controls;
		controls.dt = dt;
		controls.paused = true;
		controls.rpmValid = false;
		controls.retainedPlaying = s_router.RetainedPlaying();
		controls.playingMask = s_router.PlayingMask();
		controls.gateByPlaying = true;
		Frame frame;
		s_mixer.Update(controls, frame);
		LogLifecycleRequest(frame);
		s_router.Apply(frame, Drivables::PlayerLoadAudioGain(), dt, false);
	}

	//the main loop calls this every frame before the ride's own update, so it alone ages the drains
	void UpdateInactive(float dt)
	{
		s_router.SettleDrains(dt);
		if (!s_mixer.Active()) return;
		if (s_mixer.State() == kState_Running || s_mixer.State() == kState_Stopped) return;
		//never feed the mixer's own smoothed donor RPM back in as a physical reading
		s_router.RefreshPlaying();
		Controls controls;
		controls.dt = dt;
		controls.rpmValid = false;
		controls.retainedPlaying = s_router.RetainedPlaying();
		controls.playingMask = s_router.PlayingMask();
		controls.gateByPlaying = true;
		Frame frame;
		s_mixer.Update(controls, frame);
		LogLifecycleRequest(frame);
		s_router.Apply(frame, Drivables::PlayerLoadAudioGain(), dt, false);
		if (frame.sessionFinished) {
			s_router.ReleaseAll();
#if DRIVABLES_BUILD_MODE == 0
			LogFaultProbe("finish");
#endif
			Log("audio: session finished, peak voices %d, submissions %u, failures %u, cuts %u",
				s_router.PeakVoices(), s_router.Submissions(), s_router.Failures(), s_router.AudibleCuts());
		}
	}

	void NotifyEngineRunning()
	{
		StartupTrace::Mark("profile startup handoff begins (0.45s)");
		s_mixer.NotifyEngineRunning();
	}

	bool Cranking()
	{
		return s_mixer.Active() && s_mixer.State() == kState_Cranking;
	}

	bool SelectedHasStartSample()
	{
		return s_selected && !s_selected->startSample.empty();
	}

	bool SelectedHasShutdownSample()
	{
		return s_selected && !s_selected->shutdownSample.empty();
	}

	void NotifyCut()
	{
		s_mixer.NotifyCut();
	}

	void RequestStop()
	{
		StartupTrace::Mark("profile request shutdown");
		s_mixer.RequestStop();
	}

	void HardStop()
	{
		StartupTrace::Mark("profile hard stop");
#if DRIVABLES_BUILD_MODE == 0
		LogFaultProbe("hardstop");
#endif
		s_router.StopAll();
#if DRIVABLES_BUILD_MODE == 0
		ResetFaultProbe();
#endif
		s_mixer.Reset();
		s_shiftWasActive = false;
		s_shiftTargetSeen = false;
		s_shiftTargetLost = false;
		s_shiftTargetUnavailableLogged = false;
		s_shiftStartSwaps = 0;
		s_shiftStartClamps = 0;
	}

	bool Running()
	{
		return s_mixer.Active() && s_mixer.State() == kState_Running;
	}

	bool FadingOut()
	{
		return s_mixer.FadingOut();
	}

	//every profile voice failed to acquire, the caller must hand the engine back to legacy audio
	bool Degraded()
	{
		//a missing off-load file leaves a live on-load voice, so any continuous failure counts
		return s_mixer.Active() && s_mixer.State() == kState_Running
			&& s_router.ContinuousFailures() > 0;
	}

	bool Owning()
	{
		return s_mixer.Active() && s_mixer.State() != kState_Stopped;
	}

	int ActiveVoices()
	{
		return s_router.ActiveVoices();
	}

	int PeakVoices()
	{
		return s_router.PeakVoices();
	}

	unsigned Submissions()
	{
		return s_router.Submissions();
	}

	unsigned Failures()
	{
		return s_router.Failures();
	}

	unsigned Acquisitions()
	{
		return s_router.Acquisitions();
	}

	unsigned AudibleCuts()
	{
		return s_router.AudibleCuts();
	}

	unsigned AudibleStarts()
	{
		return s_router.AudibleStarts();
	}

	unsigned Drains()
	{
		return s_router.Drains();
	}

	float SmoothedRPM()
	{
		return s_mixer.SmoothedRPM();
	}

	float SmoothedLoad()
	{
		return s_mixer.SmoothedLoad();
	}

	float ShiftGain()
	{
		return s_mixer.ShiftGain();
	}

	float PhysicalRPM()
	{
		return s_mixer.PhysicalRPM();
	}

	float RawLoad()
	{
		return s_mixer.RawLoad();
	}

	float FilteredLoad()
	{
		return s_mixer.FilteredLoad();
	}

	float ShiftProgress()
	{
		return s_mixer.ShiftProgress();
	}

	float CentsPerSecond()
	{
		return s_mixer.CentsPerSecond();
	}

	int IntervalChanges()
	{
		return s_mixer.IntervalChanges();
	}

	int NodeSwaps()
	{
		return s_mixer.NodeSwaps();
	}

	void SpeedRange(float& lowest, float& highest)
	{
		lowest = 0;
		highest = 0;
		for (int voice = 0; voice < kMaxVoices; voice++) {
			float speed = s_mixer.VoiceSpeed(voice);
			if (speed <= 0) continue;
			if (lowest <= 0 || speed < lowest) lowest = speed;
			if (speed > highest) highest = speed;
		}
	}

	void ResetTelemetry()
	{
		s_router.ResetCounters();
	}
}
