#include "drivables/HordeDiagnostics.h"
#include "HordeDiagnosticFormats.h"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <thread>
#include <vector>

namespace Diagnostics = Drivables::HordeDiagnostics;

static std::vector<std::array<uint32_t, kCategories>> s_reports;
static const std::thread::id s_main = std::this_thread::get_id();

void Log(const char* format, ...)
{
	assert(std::this_thread::get_id() == s_main);
	assert(!Diagnostics::Suppress(format));
	char line[512];
	va_list args;
	va_start(args, format);
	int length = vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	assert(length > 0 && length < int(sizeof(line)));
	std::array<uint32_t, kCategories> counts{};
	int consumed = 0;
	assert(sscanf(line, "horde diagnostics: suppressed lines sweep %u runover %u pedestrian %u audio %u retirement %u physics %u camera %u combat %u%n",
			   &counts[0], &counts[1], &counts[2], &counts[3], &counts[4], &counts[5], &counts[6], &counts[7], &consumed)
		== kCategories);
	assert(consumed == length);
	s_reports.push_back(counts);
}

static std::array<uint64_t, kCategories> Total()
{
	std::array<uint64_t, kCategories> total{};
	for (const auto& report : s_reports) {
		for (unsigned i = 0; i < total.size(); ++i) total[i] += report[i];
	}
	return total;
}

static void Basic()
{
	Diagnostics::Reset();
	assert(!Diagnostics::Suppress(nullptr));
	for (const auto& message : kAllowed) assert(!Diagnostics::Suppress(message.format));
	Diagnostics::Update(100);
	assert(s_reports.empty());
	Diagnostics::SetActive(true);
	assert(!Diagnostics::Suppress(nullptr));
	assert(!Diagnostics::Suppress("sweep: failed actor %08X"));
	assert(!Diagnostics::Suppress("pedestrian: error %s"));
	assert(!Diagnostics::Suppress("sim: oneshot error %s vol %.2f"));
	assert(!Diagnostics::Suppress("horde: XP award failed %08X"));
	for (const char* format : kRetained) assert(!Diagnostics::Suppress(format));
	std::array<uint32_t, kCategories> expected{};
	for (const auto& message : kAllowed) {
		assert(Diagnostics::Suppress(message.format));
		++expected[message.category];
		std::string suffix = std::string(message.format) + " error %s";
		assert(!Diagnostics::Suppress(suffix.c_str()));
		std::string prefix = std::string("error: ") + message.format;
		assert(!Diagnostics::Suppress(prefix.c_str()));
		std::string copy = message.format;
		assert(Diagnostics::Suppress(copy.c_str()));
		++expected[message.category];
	}
	assert(s_reports.empty());
	Diagnostics::Update(0);
	Diagnostics::Update(-1);
	Diagnostics::Update(std::numeric_limits<float>::quiet_NaN());
	Diagnostics::Update(std::numeric_limits<float>::infinity());
	Diagnostics::Update(4);
	assert(s_reports.empty());
	Diagnostics::SetActive(true);
	Diagnostics::Update(1);
	assert(s_reports.size() == 1 && s_reports.back() == expected);
	Diagnostics::Update(10);
	assert(s_reports.size() == 1);
	assert(Diagnostics::Suppress(kAllowed[0].format));
	Diagnostics::Update(2);
	assert(s_reports.size() == 1);
	Diagnostics::SetActive(false);
	assert(s_reports.size() == 2);
	assert((s_reports.back() == std::array<uint32_t, kCategories>{1}));
	Diagnostics::SetActive(false);
	Diagnostics::Reset();
	Diagnostics::Update(100);
	assert(s_reports.size() == 2);
	assert(!Diagnostics::Suppress(kAllowed[0].format));
	Diagnostics::SetActive(true);
	assert(Diagnostics::Suppress(kAllowed[0].format));
	Diagnostics::Reset();
	assert(s_reports.size() == 3);
	assert((s_reports.back() == std::array<uint32_t, kCategories>{1}));
	Diagnostics::SetActive(true);
	Diagnostics::Update(5);
	Diagnostics::SetActive(false);
	assert(s_reports.size() == 3);
	s_reports.clear();
}

static void Concurrent(bool reset)
{
	Diagnostics::SetActive(true);
	std::atomic<bool> start{false};
	std::atomic<bool> stopped{false};
	std::atomic<unsigned> issued{0};
	std::atomic<uint64_t> accepted[kCategories]{};
	std::vector<std::thread> workers;
	for (unsigned worker = 0; worker < 8; ++worker) {
		workers.emplace_back([&, worker] {
			while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
			for (unsigned i = 0; i < 25000; ++i) {
				if (i == 10000) {
					while (!stopped.load(std::memory_order_acquire)) std::this_thread::yield();
				}
				const auto& message = kAllowed[(i + worker) % std::size(kAllowed)];
				if (Diagnostics::Suppress(message.format)) accepted[message.category].fetch_add(1, std::memory_order_relaxed);
				issued.fetch_add(1, std::memory_order_relaxed);
			}
		});
	}
	start.store(true, std::memory_order_release);
	while (issued.load(std::memory_order_relaxed) < 20000) {
		Diagnostics::Update(5);
		std::this_thread::yield();
	}
	if (reset) Diagnostics::Reset();
	else Diagnostics::SetActive(false);
	stopped.store(true, std::memory_order_release);
	for (auto& worker : workers) worker.join();
	const auto totals = Total();
	uint64_t suppressed = 0;
	for (unsigned i = 0; i < totals.size(); ++i) {
		assert(totals[i] == accepted[i].load());
		suppressed += totals[i];
	}
	assert(suppressed > 0 && suppressed < issued.load());
	Diagnostics::SetActive(true);
	Diagnostics::Update(5);
	assert(Total() == totals);
	Diagnostics::SetActive(false);
	s_reports.clear();
}

int main()
{
	Basic();
	Concurrent(false);
	Concurrent(true);
	puts("horde diagnostics production harness passed");
}
