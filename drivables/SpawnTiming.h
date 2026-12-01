#pragma once
#include <windows.h>

//wall time of the steps that place a rider, to find which of them makes a spawn hitch

namespace Drivables::SpawnTiming {
	inline double NowMs()
	{
		LARGE_INTEGER now, frequency;
		QueryPerformanceCounter(&now);
		QueryPerformanceFrequency(&frequency);
		return 1000.0 * (double)now.QuadPart / (double)frequency.QuadPart;
	}

	//milliseconds since it started or last lapped
	struct Clock {
		double last = NowMs();

		float Lap()
		{
			double now = NowMs();
			float ms = (float)(now - last);
			last = now;
			return ms;
		}

		float Peek() const { return (float)(NowMs() - last); }
	};

	//one rider's placement by step, summed over its retries. search is whatever the caller spent outside SpawnRide
	struct Rider {
		float clear = 0, vehicle = 0, hull = 0, driver = 0, start = 0;

		float Placed() const { return clear + vehicle + hull + driver + start; }
	};
}
