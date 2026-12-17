#pragma once
class TESObjectREFR;

namespace Drivables::HorseVoice
{
	enum Priority : unsigned { Recovery = 1, Greeting, Friendly, Alarm, Pain };
	//the file a mount plays for a horse recording, null when no file of its own fits
	const char* Path(TESObjectREFR* horse, const char* path, char (&out)[260], bool voice = true);
	//the creature sound an own-voice mount plays in a horse recording's place, -1 for none
	int CreatureSlot(TESObjectREFR* horse, const char* path);
	//an own-voice mount plays its creature sound here and gets null, any other the file to play
	const char* Route(TESObjectREFR* horse, const char* path, char (&out)[260], bool voice = false);
	bool Play(unsigned horseID, const char* path, float gain, Priority priority, float seconds);
	void Reserve(unsigned horseID, Priority priority, float seconds);
	void Foley(unsigned horseID, const char* path, float gain);
	void Update(float dt);
	void Reset();
}
