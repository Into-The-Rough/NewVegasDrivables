#include "internal/prefix.h"
#include "nvse/GameObjects.h"
#include "ContextActionAudio.h"
#include "SoundPlayback.h"
#include "LoopApi.h"
#include "drivables/Config.h"
#include "drivables/VehicleRefApi.h"
#include "drivables/HorseVoice.h"
#include "drivables/Log.h"

namespace Drivables::ContextActionAudio {
	const char* Path(Cue cue)
	{
		switch (cue) {
			case Cue::Repair: return "Data\\Sound\\fx\\ui\\repairweapon\\ui_repairweapon_01.wav";
			case Cue::Restore: return "Data\\Sound\\fx\\npc\\human\\repairwall\\npc_idle_repairwall01.wav";
			case Cue::Install: return "Data\\Sound\\fx\\npc\\human\\repairwall\\screw\\npc_idle_repairwall02_screw_01.wav";
			case Cue::Cells: return "Data\\Sound\\fx\\wpn\\riflelaser\\wpn_laserrifle_reloadpt2.wav";
			case Cue::Burner: return "Data\\Sound\\fx\\wpn\\flamer\\wpn_flamer_reload.wav";
			case Cue::Storage: return "Data\\Sound\\fx\\drs\\containers\\drs_footlockermetal_open.wav";
			case Cue::Stimpak: return "Data\\Sound\\fx\\npc\\human\\using\\stimpak\\npc_human_using_stimpak.wav";
			case Cue::Petrol: return "Data\\Sound\\fx\\drivables\\actions\\petrol.wav";
			case Cue::Coolant: return "Data\\Sound\\fx\\drivables\\actions\\coolant.wav";
			case Cue::Ramp: return "Data\\Sound\\fx\\drivables\\actions\\ramp.wav";
			case Cue::Wash: return "Data\\Sound\\fx\\drivables\\actions\\wash.wav";
			case Cue::Feed: return "Data\\Sound\\fx\\drivables\\actions\\feed.wav";
			case Cue::Brush: return "Data\\Sound\\fx\\drivables\\actions\\brush.wav";
			case Cue::Saddlebags:
			case Cue::Cart: return "Data\\Sound\\fx\\drivables\\actions\\saddlebags.wav";
			case Cue::Untether: return "Data\\Sound\\fx\\drivables\\actions\\untether.wav";
			case Cue::Trailer: return "Data\\Sound\\fx\\drivables\\actions\\trailer_release.wav";
			case Cue::Mount: return "Data\\Sound\\fx\\drivables\\actions\\horse_mount.wav";
			case Cue::Dismount: return "Data\\Sound\\fx\\drivables\\actions\\horse_dismount.wav";
			case Cue::Motorcycle: return "Data\\Sound\\fx\\drivables\\actions\\motorcycle.wav";
			case Cue::Bicycle: return "Data\\Sound\\fx\\drivables\\actions\\bicycle.wav";
			case Cue::Skateboard: return "Data\\Sound\\fx\\drivables\\actions\\skateboard.wav";
			case Cue::HatchOpen: return "Data\\Sound\\fx\\drivables\\actions\\hatch_open.wav";
			case Cue::HatchClose: return "Data\\Sound\\fx\\drivables\\actions\\hatch_close.wav";
			default: return nullptr;
		}
	}

	static void PlayPath(const NiVector3& position, const char* path, float volume)
	{
		if (!path || !*path) return;
		NiVector3 at = position;
		const std::uint32_t id = 0;
		const bool ai = true, driving = false;
		const float loadGain = 1;
		float gain = SoundPlayback::ListenerGainTo(at);
		//service audio must not inherit the last ridden vehicle's bank gain
		SoundPlayback::Source source{id, ai, driving, driving, gain, loadGain, false};
		size_t length = strlen(path);
		if (path[length - 1] == '\\')
			SoundPlayback::PlayRandomFromFolder(source, path, volume, &at, false);
		else SoundPlayback::PlayOneShotVol(source, path, volume, &at);
	}

	void PlayAt(const NiVector3& position, Cue cue)
	{
		PlayPath(position, Path(cue), .8f);
	}

	void Play(std::uint32_t refID, Cue cue)
	{
		auto* vehicle = ResolveVehicleRef(refID);
		if (!vehicle || vehicle->IsDeleted() || vehicle->GetDisabled()) return;
		NiVector3 at = vehicle->position;
		Log("action audio: %08X cue %u", refID, static_cast<unsigned>(cue));
		PlayAt(at, cue);
	}

	void Acknowledge(std::uint32_t horseID)
	{
		HorseVoice::Play(horseID, "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\nose.wav", .65f,
			HorseVoice::Friendly, 1.7f);
	}

	void Boarding(std::uint32_t refID, const Config& config, bool entering, bool doorSound)
	{
		const char* path = entering ? config.sndDoorEnter : config.sndDoorExit;
		if (config.livingMount) Play(refID, entering ? Cue::Mount : Cue::Dismount);
		else if (doorSound && !SoundDisabled(path)) return;
		else if (config.deckPropulsion) Play(refID, Cue::Skateboard);
		else if (config.motorcycle || config.hoverBike) Play(refID, Cue::Motorcycle);
		else if (config.tracked || config.industrialMachine || config.vtol)
			Play(refID, entering ? Cue::HatchOpen : Cue::HatchClose);
		else {
			if (!HasExposedOccupants(config) && !config.boat && !config.fixedWing) return;
			if (SoundDisabled(path)) {
				if (IsPedalBike(config) && !config.hopper) Play(refID, Cue::Bicycle);
				return;
			}
			auto* vehicle = ResolveVehicleRef(refID);
			if (!vehicle || vehicle->IsDeleted() || vehicle->GetDisabled()) return;
			NiVector3 at = vehicle->position;
			char file[96];
			strcpy_s(file, path);
			PlayPath(at, file, entering ? config.sndDoorEnterGain : 1.0f);
		}
	}
}
