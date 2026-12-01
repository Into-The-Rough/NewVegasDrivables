#include "nvse/GameAPI.h"
#include "DeliveryCue.h"
#include "SoundPlayback.h"
#include "../drivables/Config.h"
#include "../drivables/Log.h"
#include <cstring>

namespace Drivables::DeliveryCue
{
	static const char* const kHornFolders[] = {
		"buggy", "hotrod", "motorcycle", "rustycar", "buggy736", "corvega",
		"truck", "highwayman", "golfcart", "bicycle", "pershing", "shuriken", "scrambler", "hovercraft"};
	static const char* const kHornCues[] = {
		"Data\\Sound\\fx\\drivables\\delivery\\buggy.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\hotrod.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\motorcycle.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\rustycar.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\buggy736.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\corvega.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\truck.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\highwayman.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\golfcart.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\bicycle.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\pershing.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\shuriken.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\scrambler.wav",
		"Data\\Sound\\fx\\drivables\\delivery\\hovercraft.wav"};

	static bool Folder(const char* path, const char* folder)
	{
		constexpr char prefix[] = "Data\\Sound\\fx\\drivables\\";
		if (_strnicmp(path, prefix, sizeof(prefix) - 1)) return false;
		path += sizeof(prefix) - 1;
		size_t length = strlen(folder);
		return !_strnicmp(path, folder, length) && path[length] == '\\';
	}

	const char* Select(const Config& p)
	{
		if (p.livingMount) return "Data\\Sound\\fx\\drivables\\delivery\\horse.wav";
		for (unsigned i = 0; i < sizeof(kHornFolders) / sizeof(*kHornFolders); ++i)
			if (Folder(p.sndHornLoop, kHornFolders[i]) || Folder(p.sndHorn, kHornFolders[i]))
				return kHornCues[i];
		if (!_stricmp(p.audioProfile, "alien_craft")) return "Data\\Sound\\fx\\drivables\\delivery\\alien.wav";
		if (UsesRotorcraftPresentation(p)) return "Data\\Sound\\fx\\drivables\\delivery\\rotor.wav";
		if (!_stricmp(p.audioProfile, "b29")) return "Data\\Sound\\fx\\drivables\\delivery\\b29.wav";
		if (p.fixedWing) return "Data\\Sound\\fx\\drivables\\delivery\\plane.wav";
		if (p.hopper) return Folder(p.sndJump, "pogo")
			? "Data\\Sound\\fx\\drivables\\delivery\\pogo.wav"
			: "Data\\Sound\\fx\\drivables\\delivery\\hopper.wav";
		if (Folder(p.sndIgnition, "wheelchair")) return "Data\\Sound\\fx\\drivables\\delivery\\wheelchair.wav";
		if (Folder(p.sndIgnition, "skateboard")) return "Data\\Sound\\fx\\drivables\\delivery\\skateboard.wav";
		if (IsPedalBike(p)) return "Data\\Sound\\fx\\drivables\\delivery\\bicycle.wav";
		return "Data\\Sound\\fx\\drivables\\delivery\\engine.wav";
	}

	void Play(const char* cue, unsigned vehicle, const NiVector3& at)
	{
		//value snapshots survive native sound callbacks; delivery has no active rider bank
		bool ai = true, driving = false, passive = false;
		float bankGain = 1.0f, loadGain = 1.0f;
		UInt32 vehicleID = vehicle;
		SoundPlayback::Source source{ vehicleID, ai, driving, passive, bankGain, loadGain, false };
		SoundPlayback::PlayOneShotVol(source, cue, 1.0f, &at);
		Log("delivery cue: %08X %s", vehicle, cue);
	}
}
