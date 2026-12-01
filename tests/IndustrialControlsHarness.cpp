#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include "../drivables/IndustrialControls.h"
#include "../drivables/BucketLoader.h"

struct TESObjectREFR { UInt32 refID, profile; };
static unsigned alarmStarts, alarmStops, workStarts, messages;
static bool pressed, working, stowing, blocked, obstructed, brush;
static std::function<void()> collectionCallback;

namespace Drivables
{
	struct SoundHandle { UInt32 soundKey = 0xFFFFFFFF; bool alarm = false; };
	UInt32 BuiltinVehicleLow(UInt32 id) { return id; }
	UInt8* GetVehicleNode(TESObjectREFR*) { static UInt8 node; return &node; }
	void CornerMessage(const char*) { ++messages; }
	void StartLoopFile(SoundHandle* handle, const char* path, float volume)
	{
		assert(handle->soundKey == 0xFFFFFFFF && volume > 0 && volume <= 1);
		handle->soundKey = 1;
		handle->alarm = std::strstr(path, "reverse_alarm.wav");
		if (handle->alarm) ++alarmStarts; else ++workStarts;
	}
	void StopLoopHandle(SoundHandle& handle)
	{
		if (handle.soundKey != 0xFFFFFFFF && handle.alarm) ++alarmStops;
		handle = {};
	}
	namespace OneBody { UInt32 ProfileFormForRef(TESObjectREFR* ref) { return ref->profile; } }
	namespace RideControls
	{
		enum class Action { Work, MoveForward, MoveBack, Jump, Crouch };
		bool Pressed(Action) { bool value = pressed; pressed = false; return value; }
		bool Held(Action) { return false; }
	}
	namespace BucketLoader
	{
		void Stop(UInt32) { working = stowing = blocked = false; }
		bool Working(UInt32) { return working; }
		bool Stowing(UInt32) { return stowing; }
		bool BlocksDriving(UInt32) { return working || stowing || blocked; }
		bool Obstructed(UInt32) { return obstructed; }
		bool Toggle(TESObjectREFR*, bool, const char**) { working = !working; return true; }
		void SetInput(UInt32, const Input&, bool) {}
	}
	namespace StreetCleaner
	{
		void Reset() { brush = false; }
		void Update(UInt32, UInt8*, bool powered, bool sweep, float) { brush = powered && sweep; }
		bool Running() { return brush; }
	}
	namespace SweeperCollection
	{
		void Reset() {}
		void Update(TESObjectREFR*, float, bool) { if (collectionCallback) { auto f = collectionCallback; collectionCallback = {}; f(); } }
	}
}

#define INDUSTRIAL_CONTROLS_TEST
#include "../drivables/IndustrialControls.cpp"

int main()
{
	using namespace Drivables;
	using namespace Drivables::IndustrialControls;
	for (UInt32 profile : { UInt32(0xD40), UInt32(0xD42) }) {
		Reset(); alarmStarts = alarmStops = workStarts = messages = 0;
		TESObjectREFR vehicle { profile + 1, profile };
		auto tick = [&](float speed, float reverse = 0, float throttle = 0, bool powered = true, bool ready = true) {
			DriveActions actions; actions.reverse = reverse; actions.throttle = throttle;
			Input(&vehicle, .02f, actions, powered, ready, speed);
		};
		tick(2, 1); assert(alarmStarts == 0);
		tick(0, 1); assert(alarmStarts == 1);
		for (unsigned i = 0; i < 100; ++i) tick(-1, 1);
		assert(alarmStarts == 1 && !alarmStops && !messages);
		tick(-1, 0, 1); assert(!alarmStops);
		tick(0, 0, 1); assert(alarmStops == 1);
		tick(0, 1, 0, false); assert(alarmStarts == 1);
		tick(0, 1, 0, true, false); assert(alarmStarts == 1);
		tick(0, 1); Pause(); assert(alarmStops == 2);
		tick(-1); assert(alarmStarts == 3);
		tick(std::numeric_limits<float>::quiet_NaN(), 1); assert(alarmStops == 3);
		tick(-1); Stop(vehicle.refID); assert(alarmStops == 4);
		tick(-1); Reset(); assert(alarmStops == 5);
		tick(-1); TESObjectREFR second { vehicle.refID + 1, profile }; DriveActions actions;
		Input(&second, .02f, actions, true, true, 0); assert(alarmStops == 6);
		tick(-1);
		if (profile == 0xD42) {
			pressed = true; tick(0, 1); assert(alarmStops == 7 && working);
			tick(-1, 1); assert(alarmStarts == 7);
			working = false; stowing = true; tick(-1, 1); assert(alarmStarts == 7);
		} else {
			pressed = true; tick(-1, 1); assert(workStarts == 1 && alarmStarts == 7);
			collectionCallback = [] { Reset(); }; tick(-1); assert(alarmStops == 7);
		}
		Reset();
	}
	puts("industrial reverse alarm lifecycle passed for both vehicles");
}
