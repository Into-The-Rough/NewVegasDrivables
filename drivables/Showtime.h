#pragma once

class TESObjectREFR;
struct NVSESerializationInterface;

namespace Drivables { struct Config; }

namespace Drivables::Showtime
{
	enum class Cue : UInt8 {
		NewRide,
		BigJump,
		StuckIt,
		Takeoff,
		TakeoffBomber,
		Nuke,
		Record,
		RaceTick,
		RaceGo,
		RaceArrive,
		WorldArrive,
		Count
	};

	struct Inputs
	{
		bool riding = false;
		bool aircraft = false;
		bool bomber = false;
		bool airborne = false;
		float airTime = 0;
		float verticalSpeed = 0;
		bool tumbling = false;
		float altitude = -1;
		bool fighting = false;
		bool calm = false;
		bool stingers = true;
		float volume = 1;
		float minAir = 0.55f;
		float minVerticalSpeed = 4.0f;
	};

	void Update(const Inputs& inputs, float dt);
	void Play(Cue cue);
	void Mounted(TESObjectREFR* vehicle, const Config& config, const char* name);

	struct Card
	{
		char eyebrow[48] = {};
		char title[96] = {};
		char body[128] = {};
		float alpha = 0;
	};

	void ShowCard(const char* eyebrow, const char* title, const char* body);
	bool CurrentCard(Card& out);
	bool HasCard();

	//3, 2, 1, then 0 for GO
	void Countdown(unsigned number, bool ticks);
	struct Big
	{
		char text[8] = {};
		float alpha = 0;
		float grow = 0;
	};
	bool CurrentBig(Big& out);

	enum class Tone : UInt8 { Neutral, Good, Bad };
	void Banner(const char* line, const char* detail, Tone tone, const char* note);
	struct BannerView
	{
		char line[64] = {};
		char detail[48] = {};
		char note[32] = {};
		Tone tone = Tone::Neutral;
		float alpha = 0;
	};
	bool CurrentBanner(BannerView& out);

	constexpr UInt32 kRecordType = 'DRSH';
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void Clear();
}
