#pragma once

struct NVSESerializationInterface;

//the sky a race is run under: a chosen weather held on the engine's override slot
//and a chosen hour shown by the sky alone, the game clock is never written
namespace Drivables::RaceConditions {
	enum Hour : unsigned {
		CourseHour,
		Dawn,
		Midday,
		Dusk,
		Night,
		HourCount
	};

	//weather is a form id, zero leaves the course its own
	struct Choice { unsigned weather = 0, hour = CourseHour; };

	//the weathers the ini names that are loaded, entry zero is the course's own
	unsigned WeatherCount();
	const char* WeatherName(unsigned index);
	unsigned WeatherForm(unsigned index);
	unsigned WeatherIndex(unsigned form);
	const char* HourName(unsigned hour);
	//the last choice made this session, the setup page opens on it
	Choice Last();
	void Choose(unsigned world, const Choice& choice);
	void Update();
	void Reset();
	void InitHooks();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned long version, unsigned long length);
}
