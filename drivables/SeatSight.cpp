#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "internal/netimmerse.h"
#include "drivables/SceneApi.h"
#include "drivables/SeatSight.h"
#include "drivables/DoorDamageRuntime.h"
#include "drivables/GlassDamageRuntime.h"
#include "drivables/VehicleGlass.h"
#include "drivables/Log.h"
#include <Windows.h>
#include <cmath>
#include <cstring>

namespace Drivables {
	UInt32 DrivablesFrame();
}

namespace Drivables::SeatSight {
	using namespace SeatFirePolicy;

	constexpr UInt32 kTimingFirst = 10, kTimingEvery = 100;

	static UInt32 s_frame = 0, s_surveys = 0, s_timed = 0;
	static double s_totalMs = 0, s_worstMs = 0;

	UInt64 ShellKey(TESObjectREFR* vehicle)
	{
		UInt32 shell = VehicleGlassState(vehicle->refID) | (UInt32)MissingDoorMask(vehicle->refID) << 8;
		return (UInt64)(UInt32)GetVehicleNode(vehicle) << 32 | shell;
	}

	static void Copy(char (&to)[48], const char* from)
	{
		strncpy_s(to, from ? from : "", _TRUNCATE);
	}

	void Reset()
	{
		s_frame = s_surveys = s_timed = 0;
		s_totalMs = s_worstMs = 0;
	}

	static bool Beam(const char* shape)
	{
		//light beams are triangles that stop nothing
		return shape && (!strcmp(shape, "HeadlightConeL") || !strcmp(shape, "HeadlightConeR"));
	}

	static void Time(const LARGE_INTEGER& start, UInt32 hits)
	{
		LARGE_INTEGER end, rate;
		QueryPerformanceCounter(&end);
		QueryPerformanceFrequency(&rate);
		double ms = rate.QuadPart ? (end.QuadPart - start.QuadPart) * 1000.0 / rate.QuadPart : 0;
		s_totalMs += ms;
		if (ms > s_worstMs) s_worstMs = ms;
		if (++s_timed <= kTimingFirst || s_timed % kTimingEvery == 0)
			Log("seat sight: survey %u took %.3f ms over %u triangle hits, mean %.3f ms, worst %.3f ms", s_timed, ms, hits,
				s_totalMs / s_timed, s_worstMs);
	}

	//the pick observes the cull flag: a lost pane or door is hidden and so is no part of the ride
	bool Survey(TESObjectREFR* vehicle, const NiVector3& eye, const NiVector3& direction, Seen& out)
	{
		UInt32 frame = DrivablesFrame();
		if (frame != s_frame) {
			s_frame = frame;
			s_surveys = 0;
		}
		if (s_surveys >= kSurveysPerFrame) return false;
		++s_surveys;
		out = Seen();
		auto* root = vehicle ? (NiAVObject*)GetVehicleNode(vehicle) : nullptr;
		if (!root) {
			out.shell.solid = 0;
			return true;
		}
		GlassPane panes[VehicleGlass::kPanelCapacity];
		const UInt32 paneCount = GlassPanes(vehicle, panes, VehicleGlass::kPanelCapacity);
		LARGE_INTEGER start;
		QueryPerformanceCounter(&start);
		NiPick pick(root);
		pick.pickType = NiPick::PICK_ALL;
		pick.sortType = NiPick::SORT_NO;
		pick.intersectType = NiPick::INTERSECT_TRIANGLE;
		pick.coordType = NiPick::COORDS_WORLD;
		pick.bFrontOnly = false;
		pick.observeCull = true;
		UInt32 hits = 0;
		if (pick.Pick(eye, direction)) {
			hits = pick.numResults < pick.results.Size() ? pick.numResults : pick.results.Size();
			Shell& shell = out.shell;
			for (UInt32 pass = 0; pass < 2; pass++)
				for (UInt32 i = 0; i < hits; i++) {
					NiPick::Result* hit = pick.results[i];
					if (!hit || !hit->result || !std::isfinite(hit->distance) || hit->distance < 0) continue;
					const char* shape = hit->result->GetName();
					if (Beam(shape)) continue;
					const GlassPane* pane = nullptr;
					for (UInt32 p = 0; p < paneCount && !pane; p++)
						if (panes[p].shape == hit->result) pane = &panes[p];
					if (!pass) {
						if (pane && hit->distance < shell.pane) {
							shell.pane = hit->distance;
							shell.paneBit = pane->bit;
							Copy(out.paneName, pane->name);
						} else if (!pane && hit->distance < shell.solid) {
							shell.solid = hit->distance;
							Copy(out.solidName, shape);
						}
					} else if (pane && pane->bit != shell.paneBit && hit->distance < shell.otherPane)
						shell.otherPane = hit->distance;
				}
		}
		Time(start, hits);
		return true;
	}
}
