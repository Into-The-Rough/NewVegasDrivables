#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "HorseImpactAudio.h"
#include "HorseImpactLaunchQueue.h"
#include "MaterialApi.h"
#include <cstddef>

namespace Drivables::HorseImpactAudio {
	constexpr uint32_t kCreatureJumpSound = 20;

	struct JumpSoundEntry {
		TESSound* sound; //0x00
		uint8_t chance; //0x04
		uint8_t pad[3];
	};
	static_assert(offsetof(JumpSoundEntry, chance) == 0x04);
	static_assert(sizeof(JumpSoundEntry) == 0x08);

	static constexpr const char* kPaths[static_cast<unsigned>(Bank::Count)][2] = {
		{"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\takeoff.wav",
		 "Data\\Sound\\fx\\drivables\\hap_horse\\jump\\landing.wav"},
		{"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\hard\\takeoff.wav",
		 "Data\\Sound\\fx\\drivables\\hap_horse\\jump\\hard\\landing.wav"},
		{"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\soil\\takeoff.wav",
		 "Data\\Sound\\fx\\drivables\\hap_horse\\jump\\soil\\landing.wav"},
		{"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\sand\\takeoff.wav",
		 "Data\\Sound\\fx\\drivables\\hap_horse\\jump\\sand\\landing.wav"},
		{"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\wood\\takeoff.wav",
		 "Data\\Sound\\fx\\drivables\\hap_horse\\jump\\wood\\landing.wav"},
		{"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\metal\\takeoff.wav",
		 "Data\\Sound\\fx\\drivables\\hap_horse\\jump\\metal\\landing.wav"}
	};
	static constexpr const char* kWaterPath = "Data\\Sound\\fx\\drivables\\hap_horse\\water\\splash_01.wav";
	static bool s_available[static_cast<unsigned>(Bank::Count)][2]{};
	static bool s_initialized = false, s_waterAvailable = false;
	static bool s_enabled = false, s_materials = false, s_ownTakeoff = false;
	static bool s_configured = false, s_configuredEnabled = false;
	static uint32_t s_configuredRef = 0, s_configuredGeneration = 0;
	static LaunchQueue s_launches;
	static Policy s_policy;

	void Init()
	{
		for (unsigned bank = 0; bank < static_cast<unsigned>(Bank::Count); ++bank)
			for (unsigned cue = 0; cue < 2; ++cue)
				s_available[bank][cue] = GetFileAttributesA(kPaths[bank][cue]) != INVALID_FILE_ATTRIBUTES;
		s_waterAvailable = GetFileAttributesA(kWaterPath) != INVALID_FILE_ATTRIBUTES;
		s_initialized = true;
	}

	JumpSound ConfiguredJumpSound(Actor* mount)
	{
		if (!mount || !mount->baseForm || mount->baseForm->typeID != kFormType_TESCreature)
			return JumpSound::Unknown;
		auto* creature = static_cast<TESCreature*>(mount->baseForm);
		TESCreature* visited[8]{};
		for (unsigned depth = 0; depth < 8; ++depth) {
			if (!creature || creature->typeID != kFormType_TESCreature) return JumpSound::Unknown;
			for (unsigned i = 0; i < depth; ++i)
				if (visited[i] == creature) return JumpSound::Unknown;
			visited[depth] = creature;
			//0x5f92d0 treats +0x128 as audio data with flag 0x100, otherwise as another creature.
			void* audio = creature->audioTemplate;
			if (!audio) return JumpSound::Absent;
			if (!(creature->baseData.flags & TESActorBaseData::kFlags_UseTemplate)) {
				creature = static_cast<TESCreature*>(audio);
				continue;
			}
			using Node = tList<JumpSoundEntry>::Node;
			//0x5f0ac0 is the read-only slot getter, thiscall(audio, id), ret 4; no sdk wrapper.
			Node* node = ThisCall<Node*>(0x5F0AC0, audio, kCreatureJumpSound);
			for (unsigned count = 0; node && count < 64; ++count, node = node->next) {
				//0x8256d0's native sentinel is both fields null, not a null data field alone.
				if (!node->data) return node->next ? JumpSound::Unknown : JumpSound::Absent;
				const auto& entry = *node->data;
				if (entry.sound && entry.chance) {
					if (entry.sound->typeID != kFormType_TESSound) return JumpSound::Unknown;
					return JumpSound::Present;
				}
			}
			return node ? JumpSound::Unknown : JumpSound::Absent;
		}
		return JumpSound::Unknown;
	}

	void Bind(uint32_t refID, uint32_t generation, bool enabled, bool materials, bool ownTakeoff)
	{
		uint64_t binding = enabled ? (uint64_t{generation} << 32) | refID : 0;
		if (binding == s_launches.Binding() && enabled == s_enabled
			&& materials == s_materials && ownTakeoff == s_ownTakeoff) return;
		if (!s_initialized) Init();
		s_launches.Bind(binding);
		s_enabled = enabled;
		s_materials = materials;
		s_ownTakeoff = ownTakeoff;
		s_policy.Bind(enabled ? refID : 0, generation, ownTakeoff);
	}

	void Configure(Actor* mount, uint32_t generation, bool enabled)
	{
		uint32_t refID = mount ? mount->refID : 0;
		if (s_configured && s_configuredRef == refID && s_configuredGeneration == generation
			&& s_configuredEnabled == enabled) return;
		s_configured = true;
		s_configuredRef = refID;
		s_configuredGeneration = generation;
		s_configuredEnabled = enabled;
		Bind(refID, generation, enabled, enabled,
			enabled && ConfiguredJumpSound(mount) == JumpSound::Absent);
	}

	void Reset()
	{
		s_launches.Bind(0);
		s_enabled = s_materials = s_ownTakeoff = false;
		s_configured = false;
		s_policy.Bind(0, 0, false);
	}

	void Launch(uint32_t refID, uint32_t generation)
	{
		s_launches.Push(refID, generation);
	}

	static void DrainLaunches()
	{
		if (s_launches.Consume()) s_policy.Launch();
	}

	void Observe(const HorseTravel::Observation& observation)
	{
		if (!s_enabled) return;
		DrainLaunches();
		s_policy.Observe(observation);
	}

	static Bank SurfaceBank(int material)
	{
		if (material < 0 || material > 35) return Bank::Generic;
		if (material == kHavokSand) return Bank::Sand;
		//0x83a910 returns audio categories; zero also covers cloth and organic defaults.
		switch (MaterialSurfaceType(material)) {
			case 0: return material == 0 || material == 10 ? Bank::Hard : Bank::Generic;
			case 1: return Bank::Hard;
			case 2: case 3: case 4: return Bank::Metal;
			case 5: return Bank::Wood;
			case 7: case 8: return Bank::Soil;
			default: return Bank::Generic;
		}
	}

	static Cue Select(const Event& event)
	{
		if (event.kind == Kind::None) return {};
		const char* path = nullptr;
		if (event.kind == Kind::Water) {
			if (s_waterAvailable) path = kWaterPath;
		} else {
			unsigned bank = static_cast<unsigned>(s_materials ? SurfaceBank(event.material) : Bank::Generic);
			unsigned cue = event.kind == Kind::Landing ? 1 : 0;
			if (!s_available[bank][cue]) bank = static_cast<unsigned>(Bank::Generic);
			if (s_available[bank][cue]) path = kPaths[bank][cue];
		}
		return {path, event.kind, event.flightSerial, event.material};
	}

	Cue Update(float dt, HorseTravel::Vector position, uintptr_t cell,
		const HorseHoofContact::Surface* surface)
	{
		if (!s_enabled) return {};
		s_launches.Tick(dt);
		DrainLaunches();
		return Select(s_policy.Update(dt, position, cell, surface));
	}

	Cue Crash(uint32_t refID, uint32_t generation, HorseTravel::Vector position,
		uintptr_t cell, const HorseHoofContact::Surface* surface)
	{
		if (!s_enabled) return {};
		DrainLaunches();
		return Select(s_policy.Crash(refID, generation, position, cell, surface));
	}
}
