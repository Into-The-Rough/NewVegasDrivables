#include "HorseHoofTraceContact.h"
#include "HorseHoofProfiles.h"
#include "Log.h"
#include <chrono>
#include <cstdio>

namespace HorseHoofTraceContact
{
#if DRIVABLES_BUILD_MODE == 0
	constexpr unsigned kCapacity = 131072;
	static Row s_rows[kCapacity];
	static unsigned s_count, s_dropped, s_serial, s_totals[kCount];
	static bool s_active;
	static char s_path[128];
	void Begin()
	{
		if (s_active) return;
		s_active = true;
		auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count();
		std::snprintf(s_path, sizeof(s_path), "drivables_horse_contacts_%lld_%u.csv", static_cast<long long>(stamp), ++s_serial);
		Log("hoof contact: recording %s; native four-hoof dirt/snow/water effects", s_path);
	}
	void Add(const Row& row)
	{
		if (!s_active) return;
		if (row.result < kCount) ++s_totals[row.result];
		if (s_count < kCapacity) s_rows[s_count++] = row;
		else ++s_dropped;
	}
	void End(const char* reason)
	{
		if (!s_active) return;
		s_active = false;
		FILE* file = std::fopen(s_path, "w");
		bool saved = false;
		if (file) {
			std::fprintf(file, "#hoof_contacts,4\n#end,%s\n#dropped,%u\n", reason, s_dropped);
			std::fputs("#surface,impactmixer sound category: 0=concrete 1=broken-concrete 2=metal 3=hollow-metal 4=sheet-metal 5=wood 6=sand 7=dirt 8=grass 9=water 10=chain-link 11=tile 12=carpet\n", file);
			for (unsigned i = 0; i < sizeof(HorseHoofProfiles::kProfiles) / sizeof(HorseHoofProfiles::kProfiles[0]); ++i)
				std::fprintf(file, "#profile,%u,%s\n", i, HorseHoofProfiles::kProfiles[i].name);
			std::fputs("#variant,0=regular 1=fast 2=scuff\n#hoof,0=FL 1=FR 2=HL 3=HR\n#result,0=observe 1=swing 2=window 3=miss 4=gap 5=steep 6=unknown 7=hard 8=water-no-contact 9=budget 10=dust 11=spawn-failed 12=snow 13=splash\nframe,slot,horse,hoof,profile,result,phase,x,y,z,gap,nx,ny,nz,lift,plant,raw_material,surface,land_texture,water_depth,effect_z,speed_m_s,effort,brake,scale,variant\n", file);
			for (unsigned i = 0; i < s_count; ++i) {
				const Row& r = s_rows[i];
				std::fprintf(file, "%u,%u,%08X,%u,%u,%u,%.6f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.3f,%.3f,%d,%d,%08X,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u\n",
					r.frame, r.slot, r.horse, r.hoof, r.profile, r.result, r.phase, r.x, r.y, r.z,
					r.gap, r.nx, r.ny, r.nz, r.lift, r.plant, r.material, r.surface, r.landTexture, r.waterDepth, r.effectZ, r.speed, r.effort, r.brake, r.scale, r.variant);
			}
			bool good = !std::ferror(file);
			saved = std::fclose(file) == 0 && good;
		}
		Log("hoof contact: %s %s rows %u dropped %u dust %u hard %u unknown %u water %u miss %u gap %u steep %u budget %u failed %u snow %u splash %u wet %u",
			reason, saved ? s_path : "write failed", s_count, s_dropped, s_totals[kDust], s_totals[kHard],
			s_totals[kUnknown], s_totals[kWater], s_totals[kGroundMiss], s_totals[kTooFar], s_totals[kSteep], s_totals[kBudget], s_totals[kSpawnFailed], s_totals[kSnow], s_totals[kSplash], s_totals[kWet]);
		s_count = s_dropped = 0;
		for (unsigned& total : s_totals) total = 0;
	}
#else
	static unsigned s_count = 0;
	static bool s_active = false;
	void Begin() {}
	void Add(const Row&) {}
	void End(const char*) {}
#endif
}
