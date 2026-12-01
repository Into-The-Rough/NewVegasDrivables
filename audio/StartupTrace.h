#pragma once

namespace StartupTrace
{
	bool Active();
	void Begin(unsigned vehicle, bool resume);
	void End(const char* reason);
	void Mark(const char* event);
	void Track(unsigned key, const char* path, const char* kind, float gain);
	void Gain(unsigned key, float gain);
	void Event(unsigned key, const char* event, bool stop = false);
	void Backfire(unsigned key, unsigned vehicle, bool bang, bool accepted, float gain, bool spatial);
	void ClearBackfires();
	void Tick(bool driving, unsigned menuMode, bool pipBoy, unsigned mountPhase,
		bool engineOn, float ignitionTimer);
}
