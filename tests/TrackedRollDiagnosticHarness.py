"""Verify tracked-vehicle roll-impulse attribution, multi-contact mailbox, rolling history and dev-only gating."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

core = (ROOT / "Drivables.cpp").read_text()
physics = (ROOT / "drivables/HavokPhysics.cpp").read_text()
trace_h = (ROOT / "drivables/TrackedRollTrace.h").read_text()
trace_cpp = (ROOT / "drivables/TrackedRollTrace.cpp").read_text()
project = (ROOT / "DrivablesNVSE.vcxproj").read_text()

assert 'ClCompile Include="drivables\\TrackedRollTrace.cpp"' in project
assert 'ClInclude Include="drivables\\TrackedRollTrace.h"' in project
assert 'ClInclude Include="dynamics\\TrackedRollDiagnostic.h"' in project
assert "#if DRIVABLES_BUILD_MODE == 0" in trace_h
assert "#if DRIVABLES_BUILD_MODE == 0" in trace_cpp

update = core[core.index("\tvoid Update()"):core.index("\t\tWorldClock::Begin();")]
assert update.index("TrackedRollTrace::Frame") < update.index("HullStrikes::Frame")
assert update.index("HullStrikes::Frame") < update.index("TrackedRollTrace::AfterHullLimit();")

susp = physics[physics.index("\tvoid HkApplySuspension("):physics.index("\tvoid HkApplySuspensionImpulse(")]
assert "TrackedRollTrace::StageScope" in susp
assert susp.index("TrackedRollDiagnostic::kSusp") < susp.index("HkApplySuspensionImpulse(")
assert susp.index("HkApplySuspensionImpulse(") < susp.index("TrackedRollDiagnostic::kTravel")
assert susp.index("TrackedRollDiagnostic::kTravel") < susp.index("TravelStop::Apply(")

drive = physics[physics.index("\tvoid HkApplyDriveDeltas("):physics.index("\tbool HkSetVerticalVelocity(")]
assert "TrackedRollDiagnostic::kDrive" in drive

added = physics[physics.index("\tstatic void __fastcall HkContactAdded("):physics.index("\tstatic void HkClearSlotBipedContacts(")]
assert "TrackedRollTrace::CaptureContact(" in added

test_cpp = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>
#include "dynamics/TrackedRollDiagnostic.h"

using namespace TrackedRollDiagnostic;

static void Near(float a, float b, float eps = 1e-3f)
{
	assert(std::fabs(a - b) <= eps);
}

static BodySample MakeSample(float rollDeg, float rollRate, float pitchRate = 0, float upDot = 1.0f, float speed = 5.0f)
{
	BodySample s;
	s.rollDeg = rollDeg;
	s.pitchDeg = 0;
	s.upDot = upDot;
	s.rollRate = rollRate;
	s.pitchRate = pitchRate;
	s.yawRate = 0;
	s.speed = speed;
	s.vz = 0;
	s.valid = true;
	return s;
}

static void TestSampleBody()
{
	const float axes[3][3] = {
		{1, 0, 0},
		{0, 1, 0},
		{0, 0, 1}
	};
	const float ang[3] = {0.5f, -0.25f, 0.1f};
	const float lin[3] = {30.0f, 40.0f, -10.0f};
	BodySample s = SampleBody(axes, ang, lin, 0.1f);
	assert(s.valid);
	Near(s.rollDeg, 0.0f);
	Near(s.pitchDeg, 0.0f);
	Near(s.upDot, 1.0f);
	Near(s.rollRate, 0.5f * kRadToDeg);
	Near(s.pitchRate, -0.25f * kRadToDeg);
	Near(s.yawRate, 0.1f * kRadToDeg);
	Near(s.speed, 5.0f);
	Near(s.vz, -1.0f);
	const float bad[3] = {NAN, 0, 0};
	assert(!SampleBody(axes, bad, lin, 0.1f).valid);
}

static void TestStageSeparationAndHullLimiter()
{
	Recorder rec;
	SupportState sup;
	//35 calm frames so 30 pre-trigger frames are populated
	for (uint32_t f = 1; f <= 35; ++f) {
		BodySample calm = MakeSample(0, 0);
		assert(rec.BeginFrame(0x100, 0x200, 0xABCD, f, f * 16, 0.016f, 26000.0f, 107.5f, 2e-7f, calm));
		rec.Observe(kHullLimit, calm);
		rec.FinishFrame(calm, sup, f);
		assert(!rec.Ready());
	}
	//frame 36: +24 deg/s unattributed kick, trimmed by HullStrikes::Limit by -18 deg/s,
	//then +3 drive, +4 susp, -2 travel, +1 assist, +2 crush, +0.5 other
	BodySample pre = MakeSample(2.0f, 24.0f);
	assert(rec.BeginFrame(0x100, 0x200, 0xABCD, 36, 36 * 16, 0.016f, 26000.0f, 107.5f, 2e-7f, pre));
	rec.Observe(kHullLimit, MakeSample(2.0f, 6.0f));
	rec.Observe(kOther, MakeSample(2.0f, 6.5f));
	rec.Observe(kDrive, MakeSample(2.0f, 9.5f));
	rec.Observe(kOther, MakeSample(2.0f, 9.5f));
	rec.Observe(kSusp, MakeSample(2.0f, 13.5f));
	rec.Observe(kOther, MakeSample(2.0f, 13.5f));
	rec.Observe(kTravel, MakeSample(2.0f, 11.5f));
	rec.Observe(kOther, MakeSample(2.0f, 11.5f));
	rec.Observe(kAssist, MakeSample(2.0f, 12.5f));
	rec.Observe(kOther, MakeSample(2.0f, 12.5f));
	rec.Observe(kCrush, MakeSample(2.0f, 14.5f));
	rec.FinishFrame(MakeSample(2.0f, 14.5f), sup, 36);
	assert(!rec.Ready());
	for (uint32_t f = 37; f <= 51; ++f) {
		BodySample s = MakeSample(2.0f, 14.5f);
		assert(rec.BeginFrame(0x100, 0x200, 0xABCD, f, f * 16, 0.016f, 26000.0f, 107.5f, 2e-7f, s));
		rec.Observe(kHullLimit, s);
		rec.FinishFrame(s, sup, f);
	}
	assert(rec.Ready());
	bool consumed = rec.ConsumeEpisode([&](const EpisodeMeta& meta, auto&& at) {
		assert(meta.triggerFrame == 36);
		assert(meta.reason & kReasonStageJump);
		assert(meta.triggerStage == kUnattributed);
		Near(meta.triggerValue, 24.0f);
		assert(meta.count == kPreFrames + 1 + kPostFrames);
		assert(at(0).frame == 6);
		assert(at(kPreFrames).frame == 36);
		assert(at(meta.count - 1).frame == 51);
		const FrameRecord& trig = at(kPreFrames);
		Near(trig.preLimit.rollRate, 24.0f);
		Near(trig.postLimit.rollRate, 6.0f);
		Near(trig.end.rollRate, 14.5f);
		Near(trig.stageRoll[kUnattributed], 24.0f);
		Near(trig.stageRoll[kHullLimit], -18.0f);
		Near(trig.stageRoll[kDrive], 3.0f);
		Near(trig.stageRoll[kSusp], 4.0f);
		Near(trig.stageRoll[kTravel], -2.0f);
		Near(trig.stageRoll[kAssist], 1.0f);
		Near(trig.stageRoll[kCrush], 2.0f);
		Near(trig.stageRoll[kOther], 0.5f);
		float sum = 0;
		for (unsigned s = 0; s < kStageCount; ++s) sum += trig.stageRoll[s];
		Near(sum, trig.end.rollRate - 0.0f);
	});
	assert(consumed && !rec.Ready());
}

static void TestGradualBuildupTriggerAndFlush()
{
	Recorder rec;
	SupportState sup;
	float rate = 0, angle = 0;
	uint32_t trig = 0;
	for (uint32_t f = 1; f <= 30; ++f) {
		//each step adds only +4 deg/s (below 15 deg/s threshold) until cumulative rollRate hits 36 deg/s
		rate += 4.0f;
		angle += rate * 0.016f;
		BodySample pre = MakeSample(angle, rate);
		assert(rec.BeginFrame(0x101, 0x201, 0xBEEF, f, f * 16, 0.016f, 42000.0f, 108.6f, 1.5e-7f, pre));
		rec.Observe(kHullLimit, pre);
		rec.FinishFrame(pre, sup, f);
		if (!trig && rate >= kAbsRollRateDegS) trig = f;
		if (rec.Ready()) break;
	}
	assert(trig == 9);
	assert(rec.Ready());
	bool consumed = rec.ConsumeEpisode([&](const EpisodeMeta& meta, auto&& at) {
		assert(meta.triggerFrame == 9);
		assert(!(meta.reason & kReasonStageJump));
		assert(meta.reason & kReasonRollRate);
		assert(meta.count == 9 + kPostFrames);
		assert(at(0).frame == 1);
		assert(at(meta.count - 1).frame == 24);
	});
	assert(consumed);

	//pause gap > 250 ms suppresses bogus unattributed jump
	Recorder pauseRec;
	BodySample s0 = MakeSample(0, 0);
	assert(pauseRec.BeginFrame(0x102, 0x202, 0xCAFE, 10, 1000, 0.016f, 26000.0f, 107.5f, 2e-7f, s0));
	pauseRec.FinishFrame(s0, sup, 10);
	BodySample s1 = MakeSample(0, 20.0f);
	assert(pauseRec.BeginFrame(0x102, 0x202, 0xCAFE, 11, 2000, 0.016f, 26000.0f, 107.5f, 2e-7f, s1));
	assert(!pauseRec.ActiveFrame().hasPrev);
	Near(pauseRec.ActiveFrame().stageRoll[kUnattributed], 0.0f);
	pauseRec.FinishFrame(s1, sup, 11);
	assert(!pauseRec.Ready());

	//flush mid-post-window preserves partial episode on vehicle reset
	BodySample kick = MakeSample(0, 40.0f);
	assert(pauseRec.BeginFrame(0x102, 0x202, 0xCAFE, 12, 2016, 0.016f, 26000.0f, 107.5f, 2e-7f, kick));
	pauseRec.FinishFrame(kick, sup, 12);
	assert(!pauseRec.Ready());
	assert(pauseRec.FlushPending());
	assert(pauseRec.Ready());
	assert(pauseRec.ConsumeEpisode([&](const EpisodeMeta& meta, auto&&) {
		assert(meta.triggerFrame == 12);
		assert(meta.count == 3);
	}));
}

static void TestMailboxAndRetention()
{
	ContactMailbox box;
	assert(box.Bind(0x1111, 0x2222));
	//push 70 contacts across compound shape keys 0, 5, 11, 16 -> 64 stored, 6 full drops
	for (unsigned i = 0; i < 70; ++i) {
		AddedContact c;
		c.otherBody = 0x9000 + (i % 4);
		c.oursKey = (i % 4 == 0) ? 0u : (i % 4 == 1) ? 5u : (i % 4 == 2) ? 11u : 16u;
		c.otherKey = 1000 + i;
		c.gap = -0.1f * float(i);
		c.rejected = (i < 5) ? 1 : 0;
		box.Push(0x1111, 0x2222, c);
	}
	AddedContact out[kAddedMailbox];
	unsigned busy = 0, full = 0;
	unsigned n = box.Drain(0x1111, 0x2222, out, busy, full);
	assert(n == kAddedMailbox && full == 6 && busy == 0);
	FrameRecord rec;
	for (unsigned i = 0; i < n; ++i) KeepAdded(rec, out[i]);
	assert(rec.addedTotal == kAddedMailbox && rec.addedKept == kFrameAdded);
	bool saw0 = false, saw5 = false, saw11 = false, saw16 = false;
	for (unsigned i = 0; i < rec.addedKept; ++i) {
		assert(rec.added[i].rejected == 0);
		if (rec.added[i].oursKey == 0) saw0 = true;
		if (rec.added[i].oursKey == 5) saw5 = true;
		if (rec.added[i].oursKey == 11) saw11 = true;
		if (rec.added[i].oursKey == 16) saw16 = true;
	}
	assert(saw0 && saw5 && saw11 && saw16);

	//persistent contact retention keeps top kFramePersist by impulse magnitude
	for (unsigned i = 0; i < 20; ++i) {
		PersistentContact p;
		p.impulse = float(i + 1) * 10.0f;
		p.oursKey = i;
		KeepPersistent(rec, p);
	}
	assert(rec.persistTotal == 20 && rec.persistKept == kFramePersist);
	float minKept = 1e9f;
	for (unsigned i = 0; i < rec.persistKept; ++i)
		if (rec.persist[i].impulse < minKept) minKept = rec.persist[i].impulse;
	Near(minKept, 90.0f);

	//multi-threaded push/drain stress
	std::atomic<unsigned> done{0};
	std::thread t1([&] {
		AddedContact c;
		c.oursKey = 5;
		for (unsigned i = 0; i < 5000; ++i) {
			c.otherKey = i;
			box.Push(0x1111, 0x2222, c);
		}
		done.fetch_add(1, std::memory_order_release);
	});
	std::thread t2([&] {
		AddedContact c;
		c.oursKey = 11;
		for (unsigned i = 0; i < 5000; ++i) {
			c.otherKey = i;
			box.Push(0x1111, 0x2222, c);
		}
		done.fetch_add(1, std::memory_order_release);
	});
	unsigned totalDrained = 0;
	while (done.load(std::memory_order_acquire) < 2) {
		unsigned b = 0, fl = 0;
		totalDrained += box.Drain(0x1111, 0x2222, out, b, fl);
	}
	t1.join();
	t2.join();
	unsigned b = 0, fl = 0;
	totalDrained += box.Drain(0x1111, 0x2222, out, b, fl);
	assert(totalDrained > 0);
	box.Reset();
	assert(!box.Active());
	AddedContact stale;
	assert(!box.Push(0x1111, 0x2222, stale));
}

int main()
{
	TestSampleBody();
	TestStageSeparationAndHullLimiter();
	TestGradualBuildupTriggerAndFlush();
	TestMailboxAndRetention();
	puts("PASS: tracked roll diagnostic attribution, limiter split, gradual buildup, rolling history and mailbox");
	return 0;
}
'''

mode_check_cpp = r'''
#include "drivables/TrackedRollTrace.h"
int main()
{
	Drivables::TrackedRollTrace::Frame frame;
	Drivables::TrackedRollTrace::StageScope scope(TrackedRollDiagnostic::kSusp);
	Drivables::TrackedRollTrace::AfterHullLimit();
	Drivables::TrackedRollTrace::CaptureContact(nullptr, nullptr, nullptr, nullptr, nullptr, true, false, false);
	Drivables::TrackedRollTrace::Reset();
	return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="tracked-roll-diag-") as directory:
    work = Path(directory)
    src = work / "test.cpp"
    exe = work / "test"
    src.write_text(test_cpp)
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        subprocess.run(
            ["g++", "-std=c++17", "-pthread", *flags, "-I", str(ROOT), str(src), "-o", str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)
    #verify tester and production modes compile to pure header no-ops without TrackedRollTrace.cpp
    mode_src = work / "mode.cpp"
    mode_exe = work / "mode"
    mode_src.write_text(mode_check_cpp)
    for mode in (1, 2):
        subprocess.run(
            ["g++", "-std=c++17", f"-DDRIVABLES_BUILD_MODE={mode}", "-O2", "-I", str(ROOT),
             str(mode_src), "-o", str(mode_exe)],
            check=True,
        )
        subprocess.run([str(mode_exe)], check=True)
print("PASS: TrackedRollDiagnosticHarness")
