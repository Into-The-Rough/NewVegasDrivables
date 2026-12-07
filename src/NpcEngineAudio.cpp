#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "NpcEngineAudio.h"
#include "audio/FnvAudioBackend.h"
#include "audio/VehicleAudioRouter.h"
#include "audio/SoundPlayback.h"
#include "drivables/VehicleRefApi.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::NpcEngineAudio {
	constexpr uint32_t kCapacity = 4;
	constexpr float kEnterDistance = 3500;
	constexpr float kLeaveDistance = 4000;
	constexpr float kReplaceMargin = 200;
	constexpr float kPositionPeriod = 0.05f;

	struct Entry {
		uint32_t token = 0, vehicleID = 0;
		const VehicleAudio::Profile* profile = nullptr;
		bool exhaust = false;
		NiVector3 position = {};
		float distance = 0, positionTimer = 0;
		Sound handles[VehicleAudio::kDeviceSlots];
		VehicleAudio::Mixer mixer;
		VehicleAudio::VoiceRouter router;
	};

	static Entry s_entries[kCapacity];
	static uint32_t s_nextToken = 0;

	static bool Acquire(void* context, int slot, const char* path, bool loop)
	{
		auto& entry = *static_cast<Entry*>(context);
		Sound& handle = entry.handles[slot];
		handle = Sound();
		if (!BSWin32Audio::Get() || !path || !*path) return false;
		uint32_t flags = BSGameSound::kFlag_3D | BSGameSound::kFlag_UnkBit7 | BSGameSound::kFlag_UnkBit8;
		if (loop) flags |= BSGameSound::kFlag_Loop;
		BSAudioManager::Get()->InitSoundPath(handle, path, VehicleAudio::SampleFlags(path, flags));
		if (handle.soundKey == 0xFFFFFFFF) return false;
		SoundPlayback::PlaceSound(handle, entry.position);
		return true;
	}

	static void Play(void* context, int slot)
	{
		static_cast<Entry*>(context)->handles[slot].Play();
	}

	static void StopVoice(void* context, int slot)
	{
		SoundPlayback::StopLoopHandle(false, static_cast<Entry*>(context)->handles[slot]);
	}

	static void Gain(void* context, int slot, float gain)
	{
		SoundPlayback::SetVolume(static_cast<Entry*>(context)->handles[slot], std::fmax(0.0f, std::fmin(1.0f, gain)));
	}

	static void Speed(void* context, int slot, float speed)
	{
		static_cast<Entry*>(context)->handles[slot].SetSpeed(speed);
	}

	static bool IsPlaying(void* context, int slot)
	{
		auto& handle = static_cast<Entry*>(context)->handles[slot];
		return handle.soundKey != 0xFFFFFFFF && handle.IsPlaying();
	}

	static void Move(void* context, int from, int to)
	{
		auto& entry = *static_cast<Entry*>(context);
		entry.handles[to] = entry.handles[from];
		entry.handles[from] = Sound();
	}

	static void Release(Entry& entry)
	{
		entry.router.StopAll();
		entry.mixer.Reset();
		entry.token = entry.vehicleID = 0;
		entry.profile = nullptr;
	}

	static Entry* Find(uint32_t token)
	{
		if (token)
			for (auto& entry : s_entries)
				if (entry.token == token) return &entry;
		return nullptr;
	}

	void Stop(uint32_t& token)
	{
		if (Entry* entry = Find(token)) Release(*entry);
		token = 0;
	}

	void Reset()
	{
		for (auto& entry : s_entries) Release(entry);
	}

	static Entry* Reserve(float distance)
	{
		if (distance >= kEnterDistance) return nullptr;
		Entry* farthest = nullptr;
		for (auto& entry : s_entries) {
			if (!entry.token) return &entry;
			if (!farthest || entry.distance > farthest->distance) farthest = &entry;
		}
		if (farthest->distance < distance + kReplaceMargin) return nullptr;
		Release(*farthest);
		return farthest;
	}

	void Update(uint32_t& token, uint32_t vehicleID, const char* profileID, bool exhaust,
		const VehicleAudio::SessionInput& input)
	{
		if (!(input.dt > 0) || !std::isfinite(input.dt)) return;
		TESObjectREFR* vehicle = ResolveVehicleRef(vehicleID);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!vehicle || !player || !vehicle->parentCell || !player->parentCell
			|| vehicle->IsDeleted() || vehicle->GetDisabled() || !vehicle->GetRefNiNode()
			|| (vehicle->parentCell != player->parentCell
				&& (!vehicle->parentCell->worldSpace
					|| vehicle->parentCell->worldSpace != player->parentCell->worldSpace))) {
			Stop(token);
			return;
		}
		NiVector3 position = vehicle->position;
		float dx = position.x - player->position.x, dy = position.y - player->position.y;
		float dz = position.z - player->position.z;
		float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (!std::isfinite(distance) || distance >= kLeaveDistance) {
			Stop(token);
			return;
		}
		const auto* profile = VehicleAudio::LookupProfile(profileID);
		if (!profile) {
			Stop(token);
			return;
		}
		Entry* entry = Find(token);
		bool started = false;
		if (entry && (entry->vehicleID != vehicleID || entry->profile != profile || entry->exhaust != exhaust)) {
			Stop(token);
			entry = nullptr;
		}
		if (!entry) {
			token = 0;
			for (auto& other : s_entries)
				if (other.token && other.vehicleID == vehicleID) Release(other);
			entry = Reserve(distance);
			if (!entry) return;
			do {
				++s_nextToken;
			} while (!s_nextToken || Find(s_nextToken));
			token = entry->token = s_nextToken;
			entry->vehicleID = vehicleID;
			entry->profile = profile;
			entry->exhaust = exhaust;
			entry->positionTimer = 0;
			VehicleAudio::AudioDevice device;
			device.context = entry;
			device.acquire = Acquire;
			device.play = Play;
			device.stop = StopVoice;
			device.setGain = Gain;
			device.setSpeed = Speed;
			device.isPlaying = IsPlaying;
			device.move = Move;
			entry->router.Configure(device);
			entry->router.ResetCounters();
			entry->mixer.Begin(profile, exhaust, false, false);
			started = true;
		}
		entry->position = position;
		entry->distance = distance;
		entry->positionTimer -= input.dt;
		if (entry->positionTimer <= 0) {
			entry->positionTimer = kPositionPeriod;
			for (auto& handle : entry->handles)
				if (handle.soundKey != 0xFFFFFFFF) handle.SetPos(position);
		}
		entry->router.RefreshPlaying();
		VehicleAudio::Controls controls;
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
		controls.playingMask = entry->router.PlayingMask();
		controls.gateByPlaying = true;
		VehicleAudio::Frame frame;
		entry->mixer.Update(controls, frame);
		//the session already owns ignition, clutch and other one-shot cues
		for (auto& transient : frame.transients) transient = {};
		entry->router.Apply(frame, 1.0f, input.dt);
		if (started) Log("npc engine: %08X profile %s, voices %d queued, failures %u, distance %.0f",
			vehicleID, profileID, entry->router.ActiveVoices(), entry->router.Failures(), distance);
	}

	void Pause(uint32_t vehicleID, float dt)
	{
		if (!(dt > 0) || !std::isfinite(dt)) return;
		for (auto& entry : s_entries) {
			if (!entry.token || entry.vehicleID != vehicleID) continue;
			entry.router.RefreshPlaying();
			VehicleAudio::Controls controls;
			controls.dt = dt;
			controls.paused = true;
			controls.rpmValid = false;
			controls.playingMask = entry.router.PlayingMask();
			controls.gateByPlaying = true;
			VehicleAudio::Frame frame;
			entry.mixer.Update(controls, frame);
			entry.router.Apply(frame, 1.0f, dt);
		}
	}
}
