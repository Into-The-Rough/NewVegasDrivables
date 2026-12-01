#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/FormName.h"
#include "drivables/HudApi.h"
#include "drivables/TrafficNotices.h"
#include "src/BuildMode.h"
#include <cmath>
#include <cstdio>

namespace Drivables::TrafficNotices
{
	static bool s_enabled = false;

	void Configure(bool enabled)
	{
		s_enabled = enabled;
	}

	static const char* Name(TESObjectREFR* ref, const char* fallback)
	{
		const char* name = ref && ref->baseForm ? FormFullName(ref->baseForm) : nullptr;
		return name && *name ? name : fallback;
	}

	//world +y is north and +x is east
	static const char* Compass(float dx, float dy)
	{
		static const char* const kPoints[] = { "north", "north east", "east", "south east",
			"south", "south west", "west", "north west" };
		int sector = (int)floorf(atan2f(dx, dy) / (3.14159265f / 4.0f) + 0.5f);
		return kPoints[(sector % 8 + 8) % 8];
	}

	static bool Offset(const NiVector3& at, float* distance, const char** direction)
	{
		if (!BuildMode::Testing || !s_enabled) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		float dx = at.x - pc->position.x;
		float dy = at.y - pc->position.y;
		*distance = sqrtf(dx * dx + dy * dy);
		*direction = Compass(dx, dy);
		return true;
	}

	//the spawn point is passed in, a fresh reference's move may not have published yet
	void Spawned(const NiVector3& at, TESObjectREFR* vehicle, TESObjectREFR* rider)
	{
		float distance;
		const char* direction;
		if (!vehicle || !Offset(at, &distance, &direction)) return;
		char text[192];
		snprintf(text, sizeof text, "%s spawned on %s %.0f units %s",
			Name(rider, "Nobody"), Name(vehicle, "a ride"), distance, direction);
		PlayerMessage(text);
	}

	void Ended(TESObjectREFR* vehicle, TESObjectREFR* rider, const char* outcome)
	{
		float distance;
		const char* direction;
		if (!vehicle || !Offset(vehicle->position, &distance, &direction)) return;
		char text[192];
		snprintf(text, sizeof text, "%s on %s %s %.0f units %s",
			Name(rider, "Nobody"), Name(vehicle, "a ride"), outcome, distance, direction);
		PlayerMessage(text);
	}

	void Journey(const NiVector3& at, const char* text)
	{
		float distance;
		const char* direction;
		if (!text || !Offset(at, &distance, &direction)) return;
		char line[256];
		snprintf(line, sizeof line, "Journey: %s, %.0f units %s", text, distance, direction);
		PlayerMessage(line);
	}
}
