#pragma once
class TESObjectREFR;

namespace Drivables::HorseVoice
{
	enum Priority : unsigned { Recovery = 1, Greeting, Friendly, Alarm, Pain };
	const char* Path(TESObjectREFR* horse, const char* path, char (&out)[260]);
	bool Play(unsigned horseID, const char* path, float gain, Priority priority, float seconds);
	void Reserve(unsigned horseID, Priority priority, float seconds);
	void Foley(unsigned horseID, const char* path, float gain);
	void Update(float dt);
	void Reset();
}
