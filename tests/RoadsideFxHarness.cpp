#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <initializer_list>
#include <cstdio>
#include "../drivables/RoadsideFx.h"

struct TESObjectCELL {} cell;
class TESObjectREFR {
public:
	TESObjectCELL* parentCell = &cell;
	bool deleted = false, disabled = false;
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
};
static unsigned loads = 0, starts = 0;
static bool loaderReady = true, assetReady = true, effectReady = true;
static unsigned missingBand = Drivables::RoadsideFx::kBandCount;
struct ModelLoader {
	static ModelLoader* GetSingleton() { static ModelLoader loader; return loaderReady ? &loader : nullptr; }
	void* LoadModel(const char* path, unsigned base, bool bit0, bool bit5, bool dontRetain) {
		using namespace Drivables::RoadsideFx;
		unsigned band = 0;
		while (band < kBandCount && std::strcmp(path, kPaths[band]) && std::strcmp(path, kWoodPaths[band])) ++band;
		assert(band < kBandCount);
		assert(!base && bit0 && !bit5 && !dontRetain);
		++loads; return assetReady && band != missingBand ? this : nullptr;
	}
};
namespace Drivables {
	void Log(const char*, ...) {}
	namespace RoadsideFx {
		static Matrix last;
		static Point position;
		static const char* selected;
		static bool Start(TESObjectCELL* c, const char* path, Matrix rotation, Point point) {
			assert(c == &cell); ++starts; last = rotation; position = point; selected = path;
			return effectReady;
		}
	}
}
#define ROADSIDE_FX_TEST
#include "../drivables/RoadsideFx.cpp"

int main()
{
	using namespace Drivables::RoadsideFx;
	static_assert(kReuseOrClone == 3 && kLifetime == 3.0f, "native clone and lifetime contract");
	TESObjectREFR plant;
	Impact impact{{10,20,30},{1,0,0},8};
	assert(!Spawn(&plant,impact) && !starts && !loads);
	loaderReady = false; Warm(); assert(!loads);
	loaderReady = true; Warm(); Warm(); assert(loads == 2*kBandCount);
	assert(Spawn(&plant,impact) && starts == 1 && position.z == 30);
	assert(last.m[0][1] == 1 && last.m[2][2] == 1 && selected == kPaths[2]);
	assert(position.x == 10 && position.y == 20);
	for (auto direction : {Point{1,0,0},Point{0,1,0},Point{-1,0,0},Point{0,-1,0},Point{-1,2,0},Point{0,0,0}}) {
		impact.direction = direction; assert(Spawn(&plant,impact));
		for (unsigned a = 0; a < 3; ++a) for (unsigned b = 0; b < 3; ++b) {
			float dot = 0; for (unsigned k = 0; k < 3; ++k) dot += last.m[k][a] * last.m[k][b];
			assert(std::fabs(dot - (a == b ? 1.f : 0.f)) < .0001f);
		}
		assert(last.m[0][2] == 0 && last.m[1][2] == 0 && last.m[2][2] == 1);
		float length = std::hypot(direction.x,direction.y);
		if (length > 0) {
			assert(std::fabs(last.m[0][1] - direction.x / length) < .0001f);
			assert(std::fabs(last.m[1][1] - direction.y / length) < .0001f);
		}
	}
	for (unsigned band = 0; band < kBandCount; ++band) {
		impact.speed = band * kSpeedStep; assert(Spawn(&plant,impact) && selected == kPaths[band]);
		assert(Spawn(&plant,impact,true) && selected == kWoodPaths[band] && position.z == 30);
		if (band + 1 < kBandCount) {
			impact.speed += kSpeedStep * .5f - .001f;
			assert(Spawn(&plant,impact) && selected == kPaths[band]);
			impact.speed = (band + .5f) * kSpeedStep;
			assert(Spawn(&plant,impact) && selected == kPaths[band + 1]);
		}
	}
	impact.speed = 13.21f; assert(Spawn(&plant,impact) && selected == kPaths[3]);
	impact.speed = 12.49f; assert(Spawn(&plant,impact) && selected == kPaths[2]);
	impact.speed = 12.5f; assert(Spawn(&plant,impact) && selected == kPaths[3]);
	impact.speed = 1000; assert(Spawn(&plant,impact) && selected == kPaths[kBandCount-1]);
	impact.speed = -1; assert(Spawn(&plant,impact) && selected == kPaths[0]);
	impact.speed = std::numeric_limits<float>::infinity(); assert(!Spawn(&plant,impact));
	impact.speed = 8; impact.point.x = std::numeric_limits<float>::quiet_NaN(); assert(!Spawn(&plant,impact));
	impact.point.x = 10; plant.disabled = true; assert(!Spawn(&plant,impact));
	plant.disabled = false; plant.parentCell = nullptr; assert(!Spawn(&plant,impact));
	plant.parentCell = &cell; effectReady = false; assert(!Spawn(&plant,impact));
	assert(loads == 2*kBandCount);
	s_attempted = false; assetReady = false; Warm(); Warm();
	assert(loads == 4*kBandCount && !Spawn(&plant,impact) && !Spawn(&plant,impact,true));
	s_attempted = false; assetReady = effectReady = true; missingBand = 3; Warm();
	assert(loads == 6*kBandCount && Spawn(&plant,impact) && Spawn(&plant,impact,true));
	impact.speed = 15; assert(!Spawn(&plant,impact) && !Spawn(&plant,impact,true));
	puts("roadside fx PASS: plant/wood retained bands once, clone flag, POD ABI, level dust, yaw/reverse/diagonal basis, recorded speed, all band boundaries, finite guards, missing individual assets");
}
