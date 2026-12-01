#include "FnvImpactBackend.h"
#include "drivables/VehicleAddonRegistry.h"
#include "audio/SoundPlayback.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace Drivables
{
	float CurrentSessionAudioGain();
	unsigned CurrentSessionImpactProfile();
	const char* CurrentSessionBodyKnockFolder();
	const char* CurrentSessionChassisCrashFolder();
}

namespace VehicleImpact
{
	namespace
	{
		constexpr unsigned kAddr_BSWin32Audio = 0x11F6D98;
		constexpr unsigned kAddr_AudioGetHandle = 0xAD7480;		//thiscall(audio, handle*, path, flags, 0)
		constexpr unsigned kAddr_SoundPlay = 0xAD8830;			//thiscall(handle, char)
		constexpr unsigned kAddr_SoundSetVolume = 0xAD89E0;		//thiscall(handle, float)
		constexpr unsigned kAddr_SoundSetSpeed = 0xAD8A90;		//thiscall(handle, float)
		constexpr unsigned kAddr_SoundSetPosition = 0xAD8B60;	//thiscall(handle, x, y, z)
		constexpr unsigned kAddr_SoundAttenuateMb = 0xAD89B0;	//thiscall(handle, u16 millibels)
		constexpr unsigned kAddr_SoundSetPriority = 0xAD9030;	//thiscall(handle, int), engine passes 255
		constexpr unsigned kAddr_LookupSoundByRefID = 0xAD73B0;	//stdcall(handle* out, refID, flags)
		constexpr unsigned kAddr_GetSoundForType = 0x839E00;	//cdecl(material, mass, speed) -> TESSound*
		constexpr unsigned kAddr_SoundAudibleAt = 0x82ECA0;		//cdecl(TESSound*, x, y, z, 1.0f) -> bool
		constexpr unsigned kInvalidHandle = 0xFFFFFFFF;
		constexpr unsigned kOneShotFlags = 0x101;
		//ImpactMixer::PlayCollisionSound flags, 3d positioned
		constexpr unsigned kEngineImpactFlags = 0x4102;
		//COLLISION_SOUND speed unit = havok m/s * 6.999 (flt_11C3D18 = 69.99 / 10)
		constexpr float kSpeedToEngine = 6.999f;
		constexpr float kChassisTrim = 0.5f;
		constexpr float kBodyKnockTrim = 0.45f;
		constexpr int kTelemetryPerSecond = 12;

		struct SoundHandle
		{
			unsigned id = kInvalidHandle;
			unsigned char success = 0;		//must stay zero, IsPlaying returns the local state when it is set
			unsigned char pad[3] = {};
			unsigned state = 0;
		};

		static_assert(sizeof(SoundHandle) == 12, "BSSoundHandle is twelve bytes");

		ParseResult s_config;
		Dispatcher s_dispatcher;
		bool s_enabled = false;
		void (*s_log)(const char*) = nullptr;
		unsigned s_rng = 0x12B9B0A5;
		float s_telemetryWindow = 0;
		int s_telemetryBudget = kTelemetryPerSecond;
		unsigned s_telemetryDropped = 0;
		bool s_missingGenericLogged = false;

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

		bool Telemetry()
		{
			if (s_telemetryBudget <= 0) {
				s_telemetryDropped++;
				return false;
			}
			s_telemetryBudget--;
			return true;
		}

		float Jitter()
		{
			s_rng = s_rng * 1664525u + 1013904223u;
			return 0.95f + (s_rng >> 16 & 0x3FF) * (0.1f / 1023.0f);
		}

		bool FolderEnabled(const char* folder)
		{
			return folder && *folder && _stricmp(folder, "none") != 0;
		}

		bool PlayFolder(const char* folder, float gain, float pitch)
		{
			char rooted[260], path[260];
			//archive enumeration roots sound paths at sound\, mirror the 0xAEA640 fx\ prefix rule
			if (!_strnicmp(folder, "fx\\", 3))
				_snprintf(rooted, sizeof(rooted) - 1, "sound\\%s", folder);
			else
				strncpy(rooted, folder, sizeof(rooted) - 1);
			rooted[sizeof(rooted) - 1] = 0;
			BSWin32Audio* audio = BSWin32Audio::Get();
			if (!audio || !Drivables::SoundPlayback::PickFromFolder(rooted, path)) {
				if (Telemetry()) Log("impact: folder resolve failed %s", folder);
				return false;
			}
			SoundHandle handle;
			((void(__thiscall*)(void*, SoundHandle*, const char*, unsigned, void*))kAddr_AudioGetHandle)(
				audio, &handle, path, kOneShotFlags, nullptr);
			if (handle.id == kInvalidHandle) return false;
			gain *= Drivables::CurrentSessionAudioGain();
			if (gain < 1.0f)
				((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetVolume)(&handle, gain);
			((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetSpeed)(&handle, pitch);
			((void(__thiscall*)(SoundHandle*, char))kAddr_SoundPlay)(&handle, 0);
			return true;
		}

		void PlayEngineTier(const VoiceRequest& request)
		{
			float engineSpeed = request.speed * kSpeedToEngine;
			void* sound = ((void*(__cdecl*)(int, float, float))kAddr_GetSoundForType)(
				request.rawMaterial, s_config.profile.engineTierMass, engineSpeed);
			if (!sound) {
				if (Telemetry())
					Log("impact: engine mat %d resolved no sound (speed %.1f)",
						request.rawMaterial, engineSpeed);
				return;
			}
			if (!((bool(__cdecl*)(void*, float, float, float, float))kAddr_SoundAudibleAt)(
				sound, request.x, request.y, request.z, 1.0f))
				return;
			unsigned refID = *(unsigned*)((unsigned char*)sound + 0xC);
			SoundHandle handle;
			((SoundHandle*(__stdcall*)(SoundHandle*, unsigned, unsigned))kAddr_LookupSoundByRefID)(
				&handle, refID, kEngineImpactFlags);
			if (handle.id == kInvalidHandle) return;
			((void(__thiscall*)(SoundHandle*, int))kAddr_SoundSetPriority)(&handle, 255);
			((void(__thiscall*)(SoundHandle*, float, float, float))kAddr_SoundSetPosition)(
				&handle, request.x, request.y, request.z);
			//PlayCollisionSound formula, quieter and pitched down as the impact softens
			float ratio = engineSpeed / 400.0f;
			if (ratio > 1.0f) ratio = 1.0f;
			unsigned attenuateMb = (unsigned)((1.0f - ratio) * 3000.0f);
			((void(__thiscall*)(SoundHandle*, unsigned))kAddr_SoundAttenuateMb)(&handle, attenuateMb);
			float pitch = attenuateMb >= 1500 ? (attenuateMb - 4500.0f) / -3000.0f : 1.0f;
			((void(__thiscall*)(SoundHandle*, float))kAddr_SoundSetSpeed)(&handle, pitch);
			((void(__thiscall*)(SoundHandle*, char))kAddr_SoundPlay)(&handle, 0);
		}

		const char* KindName(ImpactKind kind)
		{
			switch (kind) {
			case kImpact_Tap: return "tap";
			case kImpact_Hit: return "hit";
			case kImpact_Break: return "break";
			case kImpact_Actor: return "actor";
			default: return "landing";
			}
		}
	}

	void SetLogger(void (*sink)(const char* message))
	{
		s_log = sink;
	}

	bool LoadImpactConfig(const char* iniPath)
	{
		s_enabled = false;
		if (!ParseImpactFile(iniPath, s_config)) {
			for (const Rejection& rejection : s_config.rejected)
				Log("impact config: [%s] %s: %s", rejection.where.c_str(),
					rejection.reason.c_str(), rejection.detail.c_str());
			Log("impact config: %u rejection(s), impact audio disabled", (unsigned)s_config.rejected.size());
			return false;
		}
		int banks = 0;
		for (int cls = 0; cls < kClass_BankCount; cls++) {
			const ImpactBank& bank = s_config.profile.banks[cls];
			if (!bank.tapFolder.empty() || !bank.hitFolder.empty() || !bank.breakFolder.empty()) banks++;
		}
		s_dispatcher.SetProfile(&s_config.profile);
		s_enabled = true;
		Log("impact config: loaded, %d bank(s), %d override(s), %d unknown key(s)",
			banks, s_config.profile.overrideCount, s_config.unknownKeys);
		return true;
	}

	bool Enabled()
	{
		return s_enabled;
	}

	void FrameBegin(float dt)
	{
		if (!s_enabled) return;
		const auto& banks = Drivables::VehicleAddons::ImpactProfiles();
		const unsigned index = Drivables::CurrentSessionImpactProfile();
		s_dispatcher.SetBanks(index < banks.size() ? &banks[index].profile : nullptr,
			index < banks.size() ? banks[index].classMask : 0);
		s_dispatcher.BeginFrame(dt);
		s_telemetryWindow += dt;
		if (s_telemetryWindow >= 1.0f) {
			s_telemetryWindow = 0;
			if (s_telemetryDropped) {
				Log("impact: %u telemetry line(s) throttled", s_telemetryDropped);
				s_telemetryDropped = 0;
			}
			s_telemetryBudget = kTelemetryPerSecond;
		}
	}

	void SubmitContact(const Contact& contact)
	{
		if (!s_enabled) return;
		s_dispatcher.Submit(contact);
	}

	void FramePresent()
	{
		if (!s_enabled) return;
		Frame frame;
		s_dispatcher.EndFrame(frame);
		const char* knockFolder = Drivables::CurrentSessionBodyKnockFolder();
		const char* crashFolder = Drivables::CurrentSessionChassisCrashFolder();
		bool customCrash = FolderEnabled(crashFolder) && frame.vehicleCrash
			&& PlayFolder(crashFolder, frame.vehicleCrashGain * kChassisTrim, Jitter());
		if (customCrash && Telemetry())
			Log("impact: vehicle crash layer gain %.2f %s", frame.vehicleCrashGain, crashFolder);
		for (int i = 0; i < frame.requestCount; i++) {
			const VoiceRequest& request = frame.requests[i];
			//the landing thud is played at the landing site, the event exists for ranking
			if (request.kind == kImpact_Landing) continue;
			if (customCrash && request.kind == kImpact_Hit
				&& request.cls == kClass_GenericRigid
				&& request.energyKJ >= s_config.profile.chassisEnergyKJ)
				continue;
			if (Telemetry())
				Log("impact: %s %s mat %d key %08X spd %.1f kJ %.1f gain %.2f %s",
					KindName(request.kind), ClassName(request.cls), request.rawMaterial,
					request.key, request.speed, request.energyKJ, request.gain,
					request.engineTier ? "engine" : request.folder);
			if (request.engineTier) PlayEngineTier(request);
			else if (request.folder) PlayFolder(request.folder, request.gain, Jitter());
		}
		if (FolderEnabled(knockFolder) && frame.vehicleKnock
			&& PlayFolder(knockFolder, frame.vehicleKnockGain * kBodyKnockTrim, Jitter())
			&& Telemetry())
			Log("impact: vehicle knock layer gain %.2f %s", frame.vehicleKnockGain, knockFolder);
		if (!customCrash && frame.chassis) {
			const char* folder = s_dispatcher.Banks(kClass_GenericRigid).Folder(kClass_GenericRigid, kImpact_Hit);
			if (folder) PlayFolder(folder, frame.chassisGain * kChassisTrim, Jitter());
			else if (!s_missingGenericLogged) {
				s_missingGenericLogged = true;
				Log("impact: chassis layer skipped, generic_rigid hit bank missing");
			}
		}
		for (int i = 0; i < frame.suppressedCount; i++) {
			const Suppressed& entry = frame.suppressed[i];
			if (Telemetry())
				Log("impact: suppressed %s %s %s key %08X", SuppressName(entry.reason),
					KindName(entry.kind), ClassName(entry.cls), entry.key);
		}
	}

	void Teardown()
	{
		if (!s_enabled) return;
		s_dispatcher.Clear();
	}
}
