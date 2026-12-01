#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Log.h"
#include "drivables/PlayerSeat.h"
#include "drivables/RideApi.h"
#include "drivables/SceneApi.h"
#include "drivables/RouteRecorder.h"
#include "dynamics/RouteMarks.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <windows.h>

namespace Drivables::RouteRecorder {
	struct Point {
		NiVector3 at;
		float wait = 0;
		char mark[sizeof AiSteering::Mark().name] = {};
	};
	static std::vector<Point> s_points;
	static char s_name[96] = "";
	static bool s_active = false;
	//units inside which a mark takes the last point laid
	constexpr float kMarkSnap = 30.0f;

	static bool NameValid(const char* name)
	{
		size_t length = name ? strlen(name) : 0;
		if (!length || length >= sizeof(s_name)) return false;
		for (const char* c = name; *c; c++)
			if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-'))
				return false;
		return true;
	}

	//the ride that carries the player, else the player
	static bool Position(NiVector3& out)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !player->parentCell) return false;
		UInt32 rideID = GetPlayerVehicle();
		if (!rideID) rideID = PlayerSeat::Vehicle();
		TESForm* form = rideID ? LookupForm(rideID) : nullptr;
		TESObjectREFR* ride = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		out = ride ? ride->position : player->position;
		return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
	}

	static float Flat(const NiVector3& a, const NiVector3& b)
	{
		float x = a.x - b.x, y = a.y - b.y;
		return std::sqrt(x * x + y * y);
	}

	bool Begin(const char* name, const char** error)
	{
		NiVector3 at;
		if (!NameValid(name)) {
			if (error) *error = "A route name is letters, digits, _ and - only.";
			return false;
		}
		if (!Position(at)) {
			if (error) *error = "The player has no position to record.";
			return false;
		}
		strcpy_s(s_name, name);
		s_points.clear();
		s_points.push_back({at});
		s_active = true;
		Log("route recorder: recording %s from %.0f/%.0f/%.0f", s_name, at.x, at.y, at.z);
		return true;
	}

	unsigned End()
	{
		if (!s_active) return 0;
		s_active = false;
		NiVector3 at;
		if (Position(at) && Flat(at, s_points.back().at) > kStep * 0.2f) s_points.push_back({at});
		if (s_points.size() < 2) {
			Log("route recorder: %s not written, it never left its first point", s_name);
			s_points.clear();
			return 0;
		}
		CreateDirectoryA("Data\\config", nullptr);
		CreateDirectoryA("Data\\config\\drivables", nullptr);
		CreateDirectoryA("Data\\config\\drivables\\routes", nullptr);
		char path[192];
		snprintf(path, sizeof path, "Data\\config\\drivables\\routes\\%s.txt", s_name);
		FILE* file = nullptr;
		fopen_s(&file, path, "w");
		if (!file) {
			Log("route recorder: %s could not be written", path);
			s_points.clear();
			return 0;
		}
		for (const Point& point : s_points) {
			fprintf(file, "%.1f %.1f %.1f", point.at.x, point.at.y, point.at.z);
			if (point.mark[0]) fprintf(file, " %s %.1f", point.mark, point.wait);
			fputc('\n', file);
		}
		fclose(file);
		unsigned count = (unsigned)s_points.size();
		Log("route recorder: %u points written to %s", count, path);
		s_points.clear();
		return count;
	}

	bool Active() { return s_active; }

	const char* Name() { return s_name; }

	void Update()
	{
		NiVector3 at;
		if (!s_active || s_points.size() >= kPointLimit || !Position(at)) return;
		if (Flat(at, s_points.back().at) >= kStep) s_points.push_back({at});
	}

	bool Mark(const char* name, float wait, const char** error)
	{
		NiVector3 at;
		const char* refusal = !s_active      ? "No route is being recorded."
			: !RouteMarks::NameValid(name)   ? "A mark name is up to 31 letters, digits, _ and -."
			: !std::isfinite(wait)           ? "The wait is a number of seconds."
			: s_points.size() >= kPointLimit ? "The route is full."
			: !Position(at)                  ? "The player has no position to mark."
											 : nullptr;
		if (refusal) {
			if (error) *error = refusal;
			return false;
		}
		//a spot on the point just laid marks that point, two points one on the other would stall the route follower
		if (Flat(at, s_points.back().at) > kMarkSnap) s_points.push_back({at});
		Point& point = s_points.back();
		point.wait = wait;
		strcpy_s(point.mark, name);
		Log("route recorder: mark %s at point %u of %s, wait %.1f", name, (unsigned)s_points.size() - 1, s_name, wait);
		return true;
	}

	void Reset()
	{
		if (s_active) Log("route recorder: %s dropped, the world changed under it", s_name);
		s_active = false;
		s_points.clear();
	}
}
