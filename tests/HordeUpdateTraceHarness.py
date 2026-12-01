"""Replay complete Drivables updates through the production phase recorder."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
windows = r'''
#pragma once
#include <cstdint>
#include <shared_mutex>
struct LARGE_INTEGER { int64_t QuadPart; };
struct SRWLOCK { std::shared_mutex lock; };
#define SRWLOCK_INIT {}
inline void AcquireSRWLockExclusive(SRWLOCK* p) { p->lock.lock(); }
inline void ReleaseSRWLockExclusive(SRWLOCK* p) { p->lock.unlock(); }
inline void AcquireSRWLockShared(SRWLOCK* p) { p->lock.lock_shared(); }
inline void ReleaseSRWLockShared(SRWLOCK* p) { p->lock.unlock_shared(); }
uint32_t GetCurrentThreadId();
bool QueryPerformanceFrequency(LARGE_INTEGER* p);
bool QueryPerformanceCounter(LARGE_INTEGER* p);
'''
fixture = r'''
#include "drivables/HordePerformance.h"
#include <windows.h>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

namespace Perf = Drivables::HordePerformance;
using Phase = Perf::UpdatePhase;
static int64_t now = 1000000, logCost = 0;
static uint32_t threadID = 1, counterCalls = 0;
static bool counterWorks = true;
static std::vector<std::string> logs;

uint32_t GetCurrentThreadId() { return threadID; }
bool QueryPerformanceFrequency(LARGE_INTEGER* p) { p->QuadPart = 1000000; return true; }
bool QueryPerformanceCounter(LARGE_INTEGER* p)
{
    ++counterCalls;
    p->QuadPart = now;
    return counterWorks;
}

void Log(const char* format, ...)
{
    char buffer[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    logs.emplace_back(buffer);
    now += logCost;
}

static void Activate()
{
    Perf::Reset();
    logs.clear();
    now += 10000000;
    Perf::Frame frame(true);
}

static void Flush()
{
    now += 5000000;
    Perf::Frame frame(true);
}

static const std::string& Find(const char* prefix)
{
    for (const auto& line : logs)
        if (line.starts_with(prefix)) return line;
    assert(false);
    return logs.front();
}

static void NoUpdates()
{
    Flush();
    for (const auto& line : logs) assert(!line.starts_with("horde update"));
}

static void EarlyReturn()
{
    Perf::UpdateTrace trace;
    now += 200;
    trace.Next(Phase::Controls);
    now += 300;
    return;
}

int main()
{
    Perf::Reset();
    counterCalls = 0;
    { Perf::UpdateTrace trace; trace.Next(Phase::Horde); }
    assert(counterCalls == 0 && logs.empty());
    Activate();
    threadID = 2;
    counterCalls = 0;
    { Perf::UpdateTrace trace; trace.Next(Phase::Horde); }
    assert(counterCalls == 0);
    threadID = 1;
    NoUpdates();

    Activate();
    { Perf::UpdateTrace trace; now += 8000; trace.Next(Phase::Horde); now += 1000; }
    { Perf::UpdateTrace trace; now += 1000; trace.Next(Phase::Horde); now += 7000; }
    Flush();
    assert(Find("horde update peak:").find("sample 1 total 9.000") != std::string::npos);
    assert(Find("horde update phase: world ").find("calls 2 avg 4.500 max 8.000 peak-update 8.000") != std::string::npos);
    assert(Find("horde update phase: horde ").find("calls 2 avg 4.000 max 7.000 peak-update 1.000") != std::string::npos);

    Activate();
    {
        Perf::UpdateTrace trace;
        now += 100;
        trace.Next(Phase::Horde);
        now += 200;
        trace.Next(Phase::Horde);
        now += 300;
        trace.Next(static_cast<Phase>(999));
        now += 100;
    }
    Flush();
    assert(Find("horde update peak:").find("total 0.700") != std::string::npos);
    assert(Find("horde update phase: horde ").find("calls 1 avg 0.600") != std::string::npos);

    Activate();
    EarlyReturn();
    Flush();
    assert(Find("horde update peak:").find("total 0.500") != std::string::npos);
    assert(Find("horde update phase: controls ").find("calls 1 avg 0.300") != std::string::npos);

    Activate();
    {
        Perf::UpdateTrace outer;
        now += 100;
        { Perf::UpdateTrace nested; nested.Next(Phase::Horde); now += 200; }
        now += 100;
    }
    Flush();
    assert(Find("horde update phase: world ").find("calls 1 avg 0.400") != std::string::npos);
    for (const auto& line : logs) assert(!line.starts_with("horde update phase: horde "));

    for (bool pause : {false, true}) {
        Activate();
        {
            Perf::UpdateTrace outer;
            if (pause) Perf::Pause(); else Perf::Reset();
            { Perf::Frame frame(true); }
            { Perf::UpdateTrace nested; now += 5000; }
            outer.Next(Phase::Horde);
        }
        { Perf::UpdateTrace trace; now += 100; }
        Flush();
        assert(Find("horde update phase: world ").find("calls 1 avg 0.100") != std::string::npos);
    }

    for (unsigned failure = 0; failure < 4; ++failure) {
        Activate();
        {
            if (failure == 0) counterWorks = false;
            Perf::UpdateTrace trace;
            counterWorks = true;
            now += 100;
            if (failure == 1) counterWorks = false;
            if (failure == 3) now -= 200;
            trace.Next(Phase::Horde);
            counterWorks = failure != 2;
        }
        counterWorks = true;
        NoUpdates();
        logs.clear();
        { Perf::UpdateTrace trace; now += 100; }
        Flush();
        assert(Find("horde update phase: world ").find("calls 1 avg 0.100") != std::string::npos);
    }

    Activate();
    { Perf::UpdateTrace trace; now += 100; }
    now += 4999000;
    size_t reportLines = 0;
    {
        Perf::UpdateTrace trace;
        now += 1000;
        trace.Next(Phase::Horde);
        logCost = 10;
        { Perf::Frame frame(true); now += 200; }
        logCost = 0;
        reportLines = logs.size();
        assert(reportLines > 2);
        logs.clear();
        trace.Next(Phase::Crowd);
        now += 2000;
    }
    Flush();
    double total = 0, sum = 0;
    unsigned sample = 0;
    assert(sscanf(Find("horde update peak:").c_str(), "horde update peak: sample %u total %lf", &sample, &total) == 2);
    assert(sample == 2);
    assert(Find("horde update phase: world ").find("calls 1 avg 1.000") != std::string::npos);
    assert(Find("horde update phase: horde ").find("calls 1 avg 0.200") != std::string::npos);
    assert(Find("horde update phase: crowd ").find("calls 1 avg 2.000") != std::string::npos);
    for (const auto& line : logs) {
        char phase[64];
        unsigned calls = 0;
        double average = 0, maximum = 0, peak = 0;
        if (sscanf(line.c_str(), "horde update phase: %63s calls %u avg %lf max %lf peak-update %lf", phase, &calls, &average, &maximum, &peak) != 5) continue;
        sum += peak;
        if (std::string(phase) == "telemetry") assert(peak == reportLines * 0.010);
    }
    assert(sum > total - 0.0001 && sum < total + 0.0001);
    assert(total > 3.2 && total < 3.3);
    puts("horde update trace: exclusive phases, aligned peak, early return, nesting, reset/pause, clock failure and report-boundary accounting passed");
}
'''
with tempfile.TemporaryDirectory(prefix="horde-update-trace-") as directory:
    path = Path(directory)
    (path / "windows.h").write_text(windows)
    (path / "test.cpp").write_text(fixture)
    exe = path / "test"
    subprocess.run(["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-pthread", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-fno-omit-frame-pointer", "-no-pie", "-I", str(path), "-I", str(root),
                    str(path / "test.cpp"), str(root / "drivables/HordePerformance.cpp"),
                    "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
