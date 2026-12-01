#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <cstdarg>

using UInt8 = std::uint8_t;
using UInt32 = std::uint32_t;
using SInt32 = std::int32_t;
struct hkpMotion {
	enum { kMotionType_FixedRigid = 5 };
	UInt8 prefix[8], type, pad[0x137];
};
class hkpRigidBody {
public:
	UInt8 prefix[8];
	void* pWorld;
	UInt8 pad[0xD4];
	hkpMotion motion;
};
static_assert(offsetof(hkpRigidBody, pWorld) == 8 && offsetof(hkpRigidBody, motion) == 0xE0);
static unsigned logs = 0;
static constexpr UInt32 harnessSites[] = {0xD8922A, 0xD9478C, 0xD94950};
static int failAfter = -1;
void Log(const char*, ...) { ++logs; }
void __stdcall WriteRelCall(UInt32 address, UInt32 target) {
	*reinterpret_cast<UInt8*>(address) = 0xE8;
	*reinterpret_cast<UInt32*>(address + 1) = target - address - 5;
	if (failAfter >= 0 && address == harnessSites[failAfter]) *reinterpret_cast<UInt8*>(harnessSites[failAfter + 1]) = 0x90;
}
#include "nvse/nvse/SafeWrite.h"
namespace Drivables::SupportDiagnostics { bool Enabled() { return true; } }
#define SUPPORT_IMPULSE_DIAGNOSTICS_TEST
#include "drivables/SupportImpulseDiagnostics.cpp"

using namespace Drivables::SupportImpulseDiagnostics;
using namespace Drivables::SupportImpulseDiagnostics::Layout;
using namespace SupportImpulseDiagnostic;

static unsigned calls[3] = {}, cases = 0, recursive = 0;
static bool resetInOriginal = false;
static const void* wanted[4];
static const Export hooks[] = {Hook<0>, Hook<1>, Hook<2>};
template<unsigned Site>
static int __cdecl Original(const void* info, const float* results, const UInt8* stream, const void* acc)
{
	++calls[Site];
	assert(info == wanted[0] && results == wanted[1] && stream == wanted[2] && acc == wanted[3]);
	if (recursive) {
		--recursive;
		assert(hooks[(Site + 1) % 3](info, results, stream, acc) == int(100 + (Site + 1) % 3));
	}
	if (resetInOriginal) { resetInOriginal = false; Reset(); std::memset((void*)0x20000000, 0xCC, 0x20000); }
	return 100 + Site;
}
static const Export originals[] = {Original<0>, Original<1>, Original<2>};
static UInt32 Target(unsigned i) { return harnessSites[i] + 5 + *reinterpret_cast<SInt32*>(harnessSites[i] + 1); }
static void Near(double a, double b) {
	if (std::fabs(a - b) > .025 + std::fabs(b) * .00001) {
		std::printf("mismatch %.9f expected %.9f\n", a, b); std::fflush(stdout); std::abort();
	}
}
static void Map(UInt32 base, unsigned size) {
	assert(VirtualAlloc(reinterpret_cast<void*>(base), size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == reinterpret_cast<void*>(base));
}
static void Load(const std::string& path) {
	std::ifstream file(path, std::ios::binary);
	file.read(reinterpret_cast<char*>(0x20000000), 0x20000);
	assert(file.gcount() == 0x20000);
}

static void MailboxCases()
{
	Mailbox mail;
	Frame out;
	Binding binding{1, 2, 3, 4, 10};
	mail.Advance(binding, 100, out);
	assert(!out.available);
	mail.Write(101, [&](const Binding&, Frame& f) {
		++f.exports;
		mail.Write(101, [&](const Binding&, Frame&) { assert(false); });
	});
	++binding.frame;
	mail.Advance(binding, 116, out);
	assert(out.available && out.exports == 1 && out.busy == 1 && out.ageMs == 15 && out.bindFrame == 10);
	mail.Write(117, [&](const Binding&, Frame& f) { ++f.exports; mail.Reset(); });
	++binding.frame;
	mail.Advance(binding, 132, out);
	assert(!out.available && out.exports == 0 && out.stale == 1);
	mail.Write(133, [&](const Binding&, Frame& f) {
		++f.exports;
		Frame blocked;
		mail.Advance(binding, 133, blocked);
		assert(blocked.busy == 1 && !blocked.available);
	});
	++binding.frame;
	mail.Advance(binding, 148, out);
	assert(!out.available && out.stale == 1);
	for (unsigned which = 0; which < 5; ++which) {
		mail.Write(149, [&](const Binding&, Frame& f) { ++f.exports; });
		if (which == 0) ++binding.body;
		if (which == 1) ++binding.world;
		if (which == 2) ++binding.vehicle;
		if (which == 3) ++binding.proxy;
		binding.frame += which == 4 ? 2 : 1;
		mail.Advance(binding, 164, out);
		assert(!out.available && out.stale == 1);
	}
	std::atomic<bool> stop{false};
	std::thread worker([&] {
		while (!stop.load()) mail.Write(200, [&](const Binding& b, Frame& f) {
			assert(b.body == binding.body && b.world == binding.world);
			++f.exports;
		});
	});
	for (unsigned i = 0; i < 10000; ++i) {
		auto next = binding;
		next.frame += i + 1;
		mail.Advance(next, 216, out);
		if (i % 7 == 0) mail.Reset();
	}
	stop.store(true); worker.join();
	mail.Reset();
	mail.Write(217, [&](const Binding&, Frame&) { assert(false); });
}

int main(int argc, char** argv)
{
	assert(argc == 2);
	Map(0xD80000, 0x20000);
	Map(0x11B0000, 0x10000);
	Map(0x20000000, 0x20000);
	const UInt8 sizes[32] = {16,16,16,16,255,48,48,64,64,64,80,64,32,48,48,64,48,48,48,48,112,112,112,144,80,32,32,96,255,255,255,255};
	const UInt8 counts[32] = {255,255,255,255,255,1,1,1,1,2,3,1,1,1,2,3,1,1,1,1,2,2,3,4,3,0,0,0,255,255,255,255};
	std::memcpy(reinterpret_cast<void*>(0x11B9414), sizes, sizeof(sizes));
	std::memcpy(reinterpret_cast<void*>(0x11B9434), counts, sizeof(counts));
	for (unsigned i = 0; i < 3; ++i) WriteRelCall(harnessSites[i], reinterpret_cast<UInt32>(originals[i]));
	assert(InitHooks());
	for (unsigned i = 0; i < 3; ++i) assert(Target(i) == reinterpret_cast<UInt32>(hooks[i]) && s_original[i] == originals[i]);
	std::ifstream expected(std::string(argv[1]) + "/expected.txt");
	std::string line;
	unsigned frame = 10;
	wanted[0] = reinterpret_cast<void*>(0x20010000);
	wanted[1] = reinterpret_cast<void*>(0x20012000);
	wanted[2] = reinterpret_cast<void*>(0x20009000);
	wanted[3] = reinterpret_cast<void*>(0x20007000);
	while (std::getline(expected, line)) {
		std::istringstream fields(line);
		std::string file;
		unsigned car, points, frictionRows;
		double linear[3], angular[3], normal[4], friction[3];
		fields >> file >> car >> points >> frictionRows;
		for (auto& value : linear) fields >> value;
		for (auto& value : angular) fields >> value;
		for (unsigned i = 0; i < points; ++i) fields >> normal[i];
		for (auto& value : friction) fields >> value;
		assert(!fields.fail());
		for (unsigned site = 0; site < 3; ++site) {
			Load(std::string(argv[1]) + "/" + file);
			std::vector<UInt8> before(0x20000);
			std::memcpy(before.data(), reinterpret_cast<void*>(0x20000000), before.size());
			Reset();
			Frame captured;
			Begin(frame, car, 0x20002000, 7, 8, captured);
			const auto logsBefore = logs;
			const auto callsBefore = calls[site];
			assert(hooks[site](wanted[0], (const float*)wanted[1], (const UInt8*)wanted[2], wanted[3]) == int(100 + site));
			assert(logs == logsBefore && calls[site] == callsBefore + 1);
			assert(!std::memcmp(before.data(), reinterpret_cast<void*>(0x20000000), before.size()));
			Begin(++frame, car, 0x20002000, 7, 8, captured);
			assert(captured.available && captured.exports == 1 && captured.matched == 1);
			assert(captured.normals == points && captured.friction == frictionRows && captured.count == points + frictionRows);
			assert(!captured.invalid && !captured.unsupported && !captured.budget && !captured.truncated);
			for (unsigned i = 0; i < 3; ++i) { Near(captured.linear[i], linear[i]); Near(captured.angularJacobian[i], angular[i]); }
			for (unsigned i = 0; i < points; ++i) Near(captured.rows[i].impulse[0], normal[i]);
			if (frictionRows) for (unsigned i = 0; i < 3; ++i) Near(captured.rows[points].impulse[i], friction[i]);
			const auto saved = captured;
			std::memset(reinterpret_cast<void*>(0x20000000), 0xCC, 0x20000);
			assert(!std::memcmp(&saved, &captured, sizeof(saved)));
			++cases;
		}
	}
	assert(cases == 96);
	Load(std::string(argv[1]) + "/00.bin");
	Binding binding{0x20000000, 0x20002000, 7, 8, 0};
	Frame captured;
	const auto* stream = (const UInt8*)wanted[2];
	const auto* values = (const float*)wanted[1];
	for (unsigned i = 0; i < 100; ++i) Scan(binding, captured, values, stream, sizes, counts);
	assert(captured.normals == 100 && captured.friction == 100 && captured.count == kRows && captured.truncated == 200 - kRows);
	std::uint8_t loop[16] = {2};
	captured = {};
	Scan(binding, captured, values, loop, sizes, counts);
	assert(captured.budget == 1);
	loop[0] = 255;
	captured = {};
	Scan(binding, captured, values, loop, sizes, counts);
	assert(captured.unsupported == 1);
	for (unsigned i = 0; i < 6; ++i) {
		Load(std::string(argv[1]) + "/00.bin");
		if (i == 0) *reinterpret_cast<UInt8*>(0x200010E8) = 2;
		if (i == 1) *reinterpret_cast<UInt32*>(0x20001008) = 0;
		if (i == 2) *reinterpret_cast<UInt32*>(0x20015000) = 0;
		if (i == 3) *reinterpret_cast<std::uint16_t*>(0x20004004) = 257;
		if (i == 4) *reinterpret_cast<UInt8*>(0x2000400A) = 0;
		if (i == 5) *reinterpret_cast<UInt32*>(0x20012000) = 0x7FC00000;
		captured = {};
		Scan(binding, captured, values, stream, sizes, counts);
		assert(captured.normals == 0);
	}
	Load(std::string(argv[1]) + "/00.bin");
	Reset(); Begin(++frame, binding.body, binding.world, 7, 8, captured);
	recursive = 1;
	assert(hooks[0](wanted[0], values, stream, wanted[3]) == 100);
	Begin(++frame, binding.body, binding.world, 7, 8, captured);
	assert(captured.normals == 2 && captured.exports == 2);
	resetInOriginal = true;
	assert(hooks[0](wanted[0], values, stream, wanted[3]) == 100);
	Begin(++frame, binding.body, binding.world, 7, 8, captured);
	assert(!captured.available && captured.stale == 1);
	Reset();
	assert(hooks[0](wanted[0], values, stream, wanted[3]) == 100);
	MailboxCases();
	for (int failure = -1; failure < 2; ++failure) {
		s_attempted = false; s_ready.store(false);
		for (unsigned i = 0; i < 3; ++i) WriteRelCall(harnessSites[i], reinterpret_cast<UInt32>(originals[i]));
		if (failure == -1) *reinterpret_cast<UInt8*>(harnessSites[2]) = 0x90;
		failAfter = failure;
		assert(!InitHooks() && !s_ready.load());
		failAfter = -1;
		for (int i = 0; i <= failure; ++i) assert(Target(i) == reinterpret_cast<UInt32>(originals[i]));
	}
	std::printf("PASS %u native fixture/site cases, byte preservation, mailbox lifetime/contention, bounds and hook chaining/rollback\n", cases);
}
