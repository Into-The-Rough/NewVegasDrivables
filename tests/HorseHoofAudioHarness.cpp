#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#ifndef _MSC_VER
#define __fastcall
#define __thiscall
#define EDX
#else
#define EDX , void*
#endif
struct NiVector3 { float x = 0, y = 0, z = 0; };

class TESSound {
public:
	uint32_t refID = 77;
};

class TESObjectREFR {
public:
	uint32_t refID = 42;
};

struct Sound { uint32_t soundKey = ~0u; };

struct BSAudioManager {
	static BSAudioManager* Get()
	{
		static BSAudioManager manager;
		return &manager;
	}
};

#include "audio/HorseHoofAudio.h"
#include "audio/HorseHoofAudioPolicy.h"
#include "audio/HorseHoofAudioPaths.h"
#include "drivables/SessionLimits.h"
constexpr uint32_t INVALID_FILE_ATTRIBUTES = ~0u, FILE_ATTRIBUTE_DIRECTORY = 16;
static unsigned missingBank = 0, failedSite = 0;
static bool invalidSite = false, unresolved = false;
static std::vector<std::string> logs;
static thread_local std::vector<std::string> paths;
static thread_local bool nested = false;
static TESSound hoof, other;
static const char* originalPath = "original.wav";
static unsigned fileChecks = 0, installs = 0, rollbacks = 0;

void Log(const char* fmt, ...)
{
	char line[256];
	va_list args;
	va_start(args, fmt);
	vsnprintf(line, sizeof(line), fmt, args);
	va_end(args);
	logs.emplace_back(line);
}

uint32_t GetFileAttributesA(const char* path)
{
	++fileChecks;
	if (missingBank && strstr(path, "wood")) return INVALID_FILE_ATTRIBUTES;
	return 0;
}

uint8_t SiteByte(uintptr_t) { return invalidSite ? 0x90 : 0xE8; }

static Sound* __fastcall NativeFilename(void* manager EDX, Sound* handle, const char* path, uint32_t flags, TESSound* sound)
{
	assert(manager == BSAudioManager::Get() && flags == 0x102 && (sound == &hoof || sound == &other));
	paths.emplace_back(path);
	handle->soundKey = unresolved ? ~0u : 123;
	return handle;
}

static void __fastcall NativeDispatch(void* EDX, TESObjectREFR*, float, float, void*);

class CallDetour {
	uintptr_t target = 0;
public:
	bool ReplaceCall(uintptr_t site, uintptr_t)
	{
		++installs;
		if ((site == 0x493681 && failedSite == 1) || (site == 0x5F2DD6 && failedSite == 2)) return false;
		target = site == 0x493681 ? reinterpret_cast<uintptr_t>(&NativeDispatch) : reinterpret_cast<uintptr_t>(&NativeFilename);
		return true;
	}

	uintptr_t GetOverwrittenAddr() const { return target; }
};

void WriteRelCall(uintptr_t site, uintptr_t target)
{
	assert(site == 0x493681 && target == reinterpret_cast<uintptr_t>(&NativeDispatch));
	++rollbacks;
}

template<class R, class... Args> R ThisCall(uint32_t address, void* self, Args... args)
{
	assert(address == 0xAD7480);
	return ((R(__thiscall*)(void*, Args...)) & NativeFilename)(self, args...);
}

#include "production.inc"
using namespace Drivables::HorseHoofAudio;

static void __fastcall NativeDispatch(void* EDX, TESObjectREFR* actor, float previous, float current, void* sequence)
{
	assert(previous == .1f && current == .2f && sequence == nullptr);
	if (nested) {
		nested = false;
		TESObjectREFR inner;
		inner.refID = 43;
		Dispatch(nullptr, nullptr, &inner, previous, current, sequence);
	}
	Sound handle;
	Filename(BSAudioManager::Get(), nullptr, &handle, originalPath, 0x102, &hoof);
	assert(s_actor == (actor ? actor->refID : 0));
}

static HorseHoofContact::Surface Surface(int material = 2, uint32_t actor = 42)
{
	HorseHoofContact::Surface s;
	s.refID = actor;
	s.generation = 3;
	s.serial = 1;
	s.cell = 1234;
	s.material = material;
	s.known = true;
	s.water = false;
	return s;
}

static void PublishSurface(unsigned slot, int material, uint32_t actor = 42)
{
	Publish(slot, actor, 3, 1234, {}, Surface(material, actor));
}

int main(int argc, char** argv)
{
	if (argc > 1) {
		failedSite = static_cast<unsigned>(argv[1][0] - '0');
		invalidSite = failedSite == 3;
		Bind(&hoof);
		assert(!s_installed && s_available == 0);
		assert(rollbacks == (failedSite == 2 ? 1u : 0u));
		std::puts("PASS call-site rejection and rollback");
		return 0;
	}
	const Bank expected[36] = {
		Bank::Stone, Bank::Generic, Bank::Dirt, Bank::Generic, Bank::Grass, Bank::Metal,
		Bank::Generic, Bank::Generic, Bank::Generic, Bank::Wood, Bank::Stone, Bank::Metal,
		Bank::Wood, Bank::Generic, Bank::Generic, Bank::Generic, Bank::Hollow, Bank::Sheet,
		Bank::Sand, Bank::Broken, Bank::Metal, Bank::Metal, Bank::Hollow, Bank::Sheet,
		Bank::Generic, Bank::Sheet, Bank::Generic, Bank::Generic, Bank::Generic, Bank::Generic,
		Bank::Generic, Bank::Generic, Bank::Generic, Bank::Generic, Bank::Generic, Bank::Generic};
	for (int raw = -2; raw < 39; ++raw) assert(MaterialBank(raw) == (raw >= 0 && raw < 36 ? expected[raw] : Bank::Generic));
	auto good = Surface();
	assert(Select(good, 42, 3, 1234, 0, 0, 0) == Bank::Dirt);
	for (unsigned fault = 0; fault < 14; ++fault) {
		auto s = good;
		float x = 0;
		switch (fault) {
			case 0: s.known = false; break;
			case 1: s.refID++; break;
			case 2: s.generation++; break;
			case 3: s.cell++; break;
			case 4: s.serial = 0; break;
			case 5: s.age = .351f; break;
			case 6: s.age = -1; break;
			case 7: s.age = NAN; break;
			case 8: s.x = NAN; break;
			case 9: x = 129; break;
			case 10: s.water = true; break;
			case 11: s.landTexture = 0x00143ABF; break;
			case 12: s.material = 8; break;
			case 13: s.material = 32; break;
		}
		assert(Select(s, 42, 3, 1234, x, 0, 0) == Bank::Generic);
	}
	Bind(&hoof);
	other.refID = 88;
	assert(s_installed && fileChecks == 45 && installs == 2);
	unsigned initialChecks = fileChecks;
	PublishSurface(0, 2);
	PublishSurface(1, 9, 43);
	Sound handle;
	assert(Initialize(42, &hoof, handle, 0x102) && handle.soundKey == 123);
	assert(paths.back().find("dirt") != std::string::npos);
	assert(!Initialize(42, &other, handle, 0x102));
	paths.clear();
	TESObjectREFR actor;
	nested = true;
	Dispatch(nullptr, nullptr, &actor, .1f, .2f, nullptr);
	assert(s_actor == 0 && paths.size() == 2);
	assert(paths[0].find("wood") != std::string::npos && paths[1].find("dirt") != std::string::npos);
	Filename(BSAudioManager::Get(), nullptr, &handle, originalPath, 0x102, &hoof);
	assert(paths.back() == originalPath);
	s_actor = 42;
	Filename(BSAudioManager::Get(), nullptr, &handle, originalPath, 0x102, &other);
	s_actor = 0;
	assert(paths.back() == originalPath);
	std::string last;
	for (unsigned i = 0; i < 20; ++i) {
		assert(Initialize(42, &hoof, handle, 0x102));
		assert(paths.back() != last);
		last = paths.back();
	}
	Tick(.1f);
	Tick(.1f);
	Tick(.1f);
	assert(Initialize(42, &hoof, handle, 0x102));
	Tick(.06f);
	assert(!Initialize(42, &hoof, handle, 0x102));
	PublishSurface(0, 2);
	Tick(.2f);
	assert(!Initialize(42, &hoof, handle, 0x102));
	PublishSurface(0, 2);
	Clear(0);
	assert(!Initialize(42, &hoof, handle, 0x102));
	assert(fileChecks == initialChecks);
	missingBank = 1;
	Bind(&hoof);
	PublishSurface(0, 9);
	assert(!Initialize(42, &hoof, handle, 0x102));
	missingBank = 0;
	Bind(&hoof);
	PublishSurface(0, 2);
	unresolved = true;
	assert(!Initialize(42, &hoof, handle, 0x102));
	unresolved = false;
	PublishSurface(1, 9, 43);
	auto worker = [](uint32_t id, const char* bank) {
		for (unsigned i = 0; i < 500; ++i) {
			TESObjectREFR actor;
			actor.refID = id;
			Dispatch(nullptr, nullptr, &actor, .1f, .2f, nullptr);
			assert(paths.back().find(bank) != std::string::npos && s_actor == 0);
		}
	};
	std::thread first(worker, 42, "dirt"), second(worker, 43, "wood");
	first.join();
	second.join();
	auto reader = [] {
		for (unsigned i = 0; i < 20000; ++i) {
			Sound handle;
			if (Initialize(42, &hoof, handle, 0x102)) assert(paths.back().find("dirt") != std::string::npos);
		}
	};
	std::thread reading(reader);
	for (unsigned i = 0; i < 20000; ++i) {
		PublishSurface(0, 9, 44);
		PublishSurface(0, 2);
	}
	reading.join();
	Bind(nullptr);
	assert(!Initialize(42, &hoof, handle, 0x102));
	std::puts("PASS 36 native materials, stale/water/snow fallback, native/direct parity, sample variation, expiry, nested dispatch, concurrent routing and atomic actor/bank publication");
}
