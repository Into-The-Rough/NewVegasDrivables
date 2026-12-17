#include "../audio/VehicleAudioProfile.h"
#include "../audio/VehicleAudioMixer.h"
#include "../audio/VehicleAudioRouter.h"
#include "../audio/PostLoadFade.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <string>
#include <vector>

using namespace VehicleAudio;

namespace
{
	const char* kGoldenDefault = "tools/beamng_audio_import/tests/golden";
	std::string g_goldenDir = kGoldenDefault;
	std::string g_registry;

	bool Near(float value, float expected, float tolerance)
	{
		return fabsf(value - expected) <= tolerance;
	}

	std::string MinimalProfileText(const char* extra = "")
	{
		std::string text =
			"[AudioProfile.test]\n"
			"sVehicleProfile=Vehicle13\n"
			"sCrossfadeCurve=linear\n"
			"sLoadCrossfadeCurve=linear\n"
			"fProfileBusTrimDb=0\n"
			"fEngineMainGainDb=0\n"
			"fPitchMinimum=0.5\n"
			"fPitchMaximum=2.0\n"
			"fRpmSmoothingSeconds=0\n"
			"fLoadSmoothingSeconds=0\n"
			"engine.on.count=3\n"
			"engine.on.0=1000|Data\\Sound\\fx\\a.wav|1\n"
			"engine.on.1=2000|Data\\Sound\\fx\\b.wav|1\n"
			"engine.on.2=4000|Data\\Sound\\fx\\c.wav|1\n";
		text += extra;
		return text;
	}

	bool ParseOne(const std::string& text, Profile& out)
	{
		ParseResult result;
		if (!ParseProfileText(text.c_str(), result)) return false;
		if (result.profiles.size() != 1) return false;
		out = result.profiles[0];
		return true;
	}

	struct FakeDevice
	{
		struct Call
		{
			int slot = 0;
			std::string path;
			bool loop = false;
		};

		std::vector<Call> acquisitions;
		std::string live[kDeviceSlots];
		float gain[kDeviceSlots] = {};
		float speed[kDeviceSlots] = {};
		int gainCalls[kDeviceSlots] = {};
		int speedCalls[kDeviceSlots] = {};
		int stops = 0;
		int audibleStops = 0;
		int plays = 0;
		bool playing[kDeviceSlots] = {};
		std::string failPath;

		void Reset()
		{
			acquisitions.clear();
			for (int slot = 0; slot < kDeviceSlots; slot++) {
				live[slot].clear();
				gain[slot] = 0;
				speed[slot] = 0;
				gainCalls[slot] = 0;
				speedCalls[slot] = 0;
				playing[slot] = false;
			}
			stops = 0;
			audibleStops = 0;
			plays = 0;
		}

		int AcquireCount(const char* path) const
		{
			int count = 0;
			for (const Call& call : acquisitions)
				if (call.path == path) count++;
			return count;
		}
	};

	bool FakeAcquire(void* context, int slot, const char* path, bool loop)
	{
		FakeDevice& device = *(FakeDevice*)context;
		FakeDevice::Call call;
		call.slot = slot;
		call.path = path ? path : "";
		call.loop = loop;
		device.acquisitions.push_back(call);
		if (!device.failPath.empty() && device.failPath == call.path) return false;
		device.live[slot] = call.path;
		return true;
	}

	void FakePlay(void* context, int slot)
	{
		FakeDevice& device = *(FakeDevice*)context;
		device.plays++;
		device.playing[slot] = true;
	}

	void FakeStop(void* context, int slot)
	{
		FakeDevice& device = *(FakeDevice*)context;
		device.stops++;
		if (device.playing[slot] && device.gain[slot] > kMuteThreshold) device.audibleStops++;
		device.live[slot].clear();
		device.playing[slot] = false;
	}

	void FakeSetGain(void* context, int slot, float value)
	{
		FakeDevice& device = *(FakeDevice*)context;
		device.gain[slot] = value;
		device.gainCalls[slot]++;
	}

	void FakeSetSpeed(void* context, int slot, float value)
	{
		FakeDevice& device = *(FakeDevice*)context;
		device.speed[slot] = value;
		device.speedCalls[slot]++;
	}

	bool FakeIsPlaying(void* context, int slot)
	{
		FakeDevice& device = *(FakeDevice*)context;
		return device.playing[slot];
	}

	void FakeMove(void* context, int from, int to)
	{
		FakeDevice& device = *(FakeDevice*)context;
		device.live[to] = device.live[from];
		device.gain[to] = device.gain[from];
		device.speed[to] = device.speed[from];
		device.playing[to] = device.playing[from];
		device.live[from].clear();
		device.gain[from] = 0;
		device.playing[from] = false;
	}

	AudioDevice MakeDevice(FakeDevice& fake)
	{
		AudioDevice device;
		device.context = &fake;
		device.acquire = FakeAcquire;
		device.play = FakePlay;
		device.stop = FakeStop;
		device.setGain = FakeSetGain;
		device.setSpeed = FakeSetSpeed;
		device.isPlaying = FakeIsPlaying;
		device.move = FakeMove;
		return device;
	}

	Controls Steady(float rpm, float dt = 1.0f / 60.0f)
	{
		Controls controls;
		controls.dt = dt;
		controls.rpm = rpm;
		controls.throttle = 1.0f;
		controls.torqueNorm = 1.0f;
		controls.clutch = 1.0f;
		controls.gear = 1;
		controls.pendingGear = 1;
		return controls;
	}

	int ActiveVoices(const Frame& frame)
	{
		int count = 0;
		for (int voice = 0; voice < kMaxVoices; voice++)
			if (frame.voices[voice].active) count++;
		return count;
	}

	float VoiceGain(const Frame& frame)
	{
		float gain = 0;
		for (int voice = 0; voice < kMaxVoices; voice++) gain += frame.voices[voice].gain;
		return gain;
	}
}

static bool ProfileParsingGate()
{
	Profile profile;
	bool parsed = ParseOne(MinimalProfileText(
		"sSample.start=Data\\Sound\\fx\\start.wav\n"
		"sSample.shutdown=Data\\Sound\\fx\\stop.wav\n"
		"fStartSeconds=2.5\n"
		"fIdleBoostDb=12\n"
		"fIdleBoostStartRPM=800\n"
		"fIdleBoostEndRPM=1500\n"
		"upshift.count=2\n"
		"upshift.0=Data\\Sound\\fx\\up_a.wav|0.8|2\n"
		"upshift.1=Data\\Sound\\fx\\up_b.wav|0.7|1\n"
		"reversal.count=1\n"
		"reversal.0=Data\\Sound\\fx\\reverse.wav|0.6|1\n"), profile);
	bool identity = parsed && profile.id == "test" && profile.vehicleProfile == "Vehicle13";
	bool banks = parsed && profile.banks[kBank_EngineOn].size() == 3
		&& profile.banks[kBank_EngineOff].empty();
	bool samples = parsed && profile.startSample == "Data\\Sound\\fx\\start.wav"
		&& Near(profile.startSeconds, 2.5f, 0.001f)
		&& Near(profile.idleBoostDb, 12.0f, 0.001f)
		&& Near(profile.idleBoostStartRPM, 800.0f, 0.001f)
		&& Near(profile.idleBoostEndRPM, 1500.0f, 0.001f);
	bool shots = parsed && profile.shots[kShot_Upshift].size() == 2
		&& Near(profile.shots[kShot_Upshift][0].weight, 2.0f, 0.001f)
		&& Near(profile.shots[kShot_Upshift][1].gain, 0.7f, 0.001f)
		&& profile.shots[kShot_Reversal].size() == 1
		&& profile.shots[kShot_Reversal][0].path == "Data\\Sound\\fx\\reverse.wav";
	bool pass = identity && banks && samples && shots;
	printf("profile parsing: id/binding %s banks %s samples %s one-shots %s -> %s\n",
		identity ? "ok" : "bad", banks ? "ok" : "bad", samples ? "ok" : "bad",
		shots ? "ok" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static bool GoldenCorpusGate()
{
	DIR* dir = opendir(g_goldenDir.c_str());
	if (!dir) {
		printf("golden corpus: cannot open %s -> FAIL\n", g_goldenDir.c_str());
		return false;
	}
	int accepted = 0, rejected = 0, failures = 0;
	std::vector<std::string> names;
	while (dirent* entry = readdir(dir)) {
		std::string name = entry->d_name;
		if (name.size() < 5 || name.compare(name.size() - 4, 4, ".ini") != 0) continue;
		names.push_back(name);
	}
	closedir(dir);
	for (const std::string& name : names) {
		std::string full = g_goldenDir + "/" + name;
		std::ifstream file(full.c_str(), std::ios::binary);
		std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		std::string expect;
		size_t marker = text.find("; expect:");
		if (marker != std::string::npos) {
			size_t start = marker + strlen("; expect:");
			size_t end = text.find('\n', start);
			expect = text.substr(start, end == std::string::npos ? end : end - start);
			while (!expect.empty() && (expect.front() == ' ' || expect.front() == '\t')) expect.erase(0, 1);
			while (!expect.empty() && (expect.back() == ' ' || expect.back() == '\r')) expect.pop_back();
		}
		ParseResult result;
		bool readable = ParseProfileText(text.c_str(), result);
		if (expect == "accept") {
			accepted++;
			if (!readable || result.profiles.empty() || !result.rejected.empty()) {
				failures++;
				printf("  %s expected accept, got %u profiles %u rejections (%s)\n", name.c_str(),
					(unsigned)result.profiles.size(), (unsigned)result.rejected.size(),
					result.rejected.empty() ? "" : result.rejected[0].reason.c_str());
			}
			continue;
		}
		rejected++;
		bool matched = false;
		for (const Rejection& rejection : result.rejected)
			if (rejection.reason == expect) matched = true;
		if (!matched) {
			failures++;
			printf("  %s expected %s, got %u rejections (%s)\n", name.c_str(), expect.c_str(),
				(unsigned)result.rejected.size(),
				result.rejected.empty() ? "none" : result.rejected[0].reason.c_str());
		}
	}
	bool pass = failures == 0 && accepted > 0 && rejected > 0;
	printf("golden corpus: %d accept %d reject %d mismatches -> %s\n",
		accepted, rejected, failures, pass ? "PASS" : "FAIL");
	return pass;
}

static bool NodeSelectionGate()
{
	std::vector<RpmNode> nodes;
	for (int index = 0; index < 3; index++) {
		RpmNode node;
		node.rpm = 1000.0f * (index + 1);
		node.path = "x";
		nodes.push_back(node);
	}
	int lower = 0, upper = 0;
	float blend = 0;
	SelectInterval(nodes, 500.0f, lower, upper, blend);
	bool below = lower == 0 && upper == 0 && Near(blend, 0, 0.0001f);
	SelectInterval(nodes, 1000.0f, lower, upper, blend);
	bool atFirst = lower == 0 && upper == 0;
	SelectInterval(nodes, 1500.0f, lower, upper, blend);
	bool middle = lower == 0 && upper == 1 && Near(blend, 0.5f, 0.0001f);
	SelectInterval(nodes, 2000.0f, lower, upper, blend);
	bool atNode = lower == 0 && upper == 1 && Near(blend, 1.0f, 0.0001f);
	SelectInterval(nodes, 2500.0f, lower, upper, blend);
	bool upperHalf = lower == 1 && upper == 2 && Near(blend, 0.5f, 0.0001f);
	SelectInterval(nodes, 9000.0f, lower, upper, blend);
	bool above = lower == 2 && upper == 2;
	bool pass = below && atFirst && middle && atNode && upperHalf && above;
	printf("node selection: below %s first %s mid %s boundary %s upper %s above %s -> %s\n",
		below ? "ok" : "bad", atFirst ? "ok" : "bad", middle ? "ok" : "bad", atNode ? "ok" : "bad",
		upperHalf ? "ok" : "bad", above ? "ok" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static bool CurveGate()
{
	bool linear = Near(CurveWeight(kCurve_Linear, 0.5f), 0.5f, 0.0001f);
	bool equal = Near(CurveWeight(kCurve_EqualPower, 0.5f), 0.70710f, 0.0005f);
	//correlated neighbours sum to unity on the linear curve and overshoot on equal power
	float correlatedLinear = CurveWeight(kCurve_Linear, 0.5f) + CurveWeight(kCurve_Linear, 0.5f);
	float correlatedEqual = CurveWeight(kCurve_EqualPower, 0.5f) + CurveWeight(kCurve_EqualPower, 0.5f);
	bool midpoint = Near(correlatedLinear, 1.0f, 0.0001f)
		&& Near(20.0f * log10f(correlatedEqual), 3.0f, 0.05f);
	bool clampLow = Near(PitchRatio(500.0f, 2000.0f, 0.75f, 1.35f), 0.75f, 0.0001f);
	bool clampHigh = Near(PitchRatio(9000.0f, 2000.0f, 0.75f, 1.35f), 1.35f, 0.0001f);
	bool exact = Near(PitchRatio(3000.0f, 2000.0f, 0.5f, 2.0f), 1.5f, 0.0001f);
	bool pass = linear && equal && midpoint && clampLow && clampHigh && exact;
	printf("curves: linear %s equal-power %s midpoint %+.2f dB pitch clamp %s -> %s\n",
		linear ? "ok" : "bad", equal ? "ok" : "bad", 20.0f * log10f(correlatedEqual),
		clampLow && clampHigh && exact ? "ok" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static bool PerNodePitchGate()
{
	Profile profile;
	if (!ParseOne(MinimalProfileText(), profile)) {
		printf("per-node pitch: parse failed -> FAIL\n");
		return false;
	}
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	mixer.Update(Steady(1500.0f), frame);
	mixer.Update(Steady(1500.0f), frame);
	float lowSpeed = 0, highSpeed = 0;
	for (int voice = 2; voice < 4; voice++) {
		if (!frame.voices[voice].active) continue;
		if (strstr(frame.voices[voice].path, "a.wav")) lowSpeed = frame.voices[voice].speed;
		if (strstr(frame.voices[voice].path, "b.wav")) highSpeed = frame.voices[voice].speed;
	}
	bool independent = Near(lowSpeed, 1.5f, 0.001f) && Near(highSpeed, 0.75f, 0.001f);
	printf("per-node pitch: lower %.3f upper %.3f -> %s\n",
		lowSpeed, highSpeed, independent ? "PASS" : "FAIL");
	return independent;
}

static bool HysteresisGate()
{
	Profile profile;
	if (!ParseOne(MinimalProfileText(), profile)) {
		printf("hysteresis: parse failed -> FAIL\n");
		return false;
	}
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	mixer.Update(Steady(1990.0f), frame);
	int before = mixer.IntervalChanges();
	//dither across the 2000 node for a second, the retained interval must survive it
	for (int step = 0; step < 60; step++)
		mixer.Update(Steady(step % 2 ? 2010.0f : 1990.0f), frame);
	int dithered = mixer.IntervalChanges() - before;
	//a sustained move past the band commits only after the dwell
	mixer.Update(Steady(3000.0f), frame);
	int immediate = mixer.IntervalChanges() - before;
	int dwellFrames = (int)(kNodeDwellSeconds * 60.0f) + 3;
	for (int step = 0; step < dwellFrames; step++) mixer.Update(Steady(3000.0f), frame);
	int settled = mixer.IntervalChanges() - before;
	bool pass = dithered == 0 && immediate == 0 && settled == 1;
	printf("hysteresis: dither changes %d immediate %d settled %d -> %s\n",
		dithered, immediate, settled, pass ? "PASS" : "FAIL");
	return pass;
}

static bool SlotTransitionGate()
{
	Profile profile;
	if (!ParseOne(MinimalProfileText(), profile)) {
		printf("slot transition: parse failed -> FAIL\n");
		return false;
	}
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 4; step++) mixer.Update(Steady(1500.0f), frame);
	const char* firstLow = frame.voices[2].path;
	const char* firstHigh = frame.voices[3].path;
	float departingGain = 0;
	//walk up past the 2000 node, the shared node keeps its slot and the departing one leaves at zero gain
	for (int step = 0; step < 30; step++) {
		mixer.Update(Steady(1999.0f), frame);
		for (int voice = 2; voice < 4; voice++)
			if (frame.voices[voice].active && frame.voices[voice].path == firstLow)
				departingGain = frame.voices[voice].gain;
	}
	for (int step = 0; step < 30; step++) mixer.Update(Steady(2600.0f), frame);
	bool sharedKept = false;
	bool enteringPresent = false;
	int slotOfShared = -1;
	for (int voice = 2; voice < 4; voice++) {
		if (!frame.voices[voice].active) continue;
		if (frame.voices[voice].path == firstHigh) {
			sharedKept = true;
			slotOfShared = voice;
		}
		if (strstr(frame.voices[voice].path, "c.wav")) enteringPresent = true;
	}
	bool departingGone = true;
	for (int voice = 2; voice < 4; voice++)
		if (frame.voices[voice].active && frame.voices[voice].path == firstLow) departingGone = false;
	bool zeroHandover = departingGain <= 0.02f;
	bool pass = sharedKept && enteringPresent && departingGone && zeroHandover && slotOfShared == 3;
	printf("slot transition: shared kept %s entering %s departing gone %s handover gain %.4f -> %s\n",
		sharedKept ? "ok" : "bad", enteringPresent ? "ok" : "bad", departingGone ? "ok" : "bad",
		departingGain, pass ? "PASS" : "FAIL");
	return pass;
}

static bool LoadGate()
{
	bool coast = Near(ComputeLoad(0, 0, 1.0f), 0, 0.0001f);
	bool full = Near(ComputeLoad(1.0f, 1.0f, 1.0f), 1.0f, 0.0001f);
	bool declutched = ComputeLoad(1.0f, 1.0f, 0) < ComputeLoad(1.0f, 1.0f, 1.0f);
	float off = 0, on = 0;
	LoadBlend(kCurve_Linear, 0.25f, true, true, true, 1.0f, off, on);
	bool blended = Near(off, 0.75f, 0.0001f) && Near(on, 0.25f, 0.0001f);
	LoadBlend(kCurve_Linear, 0.25f, false, true, true, 1.0f, off, on);
	bool missingOff = Near(off, 0, 0.0001f) && Near(on, 1.0f, 0.0001f);
	LoadBlend(kCurve_Linear, 0.25f, true, false, true, 1.0f, off, on);
	bool missingOn = Near(off, 1.0f, 0.0001f) && Near(on, 0, 0.0001f);
	//omit must not silently behave as use-on-load
	LoadBlend(kCurve_Linear, 0.25f, false, true, false, 1.0f, off, on);
	bool omitHonoured = Near(on, 0.25f, 0.0001f);
	missingOff = missingOff && omitHonoured;
	float smoothed = 0;
	for (int step = 0; step < 12; step++) smoothed = SmoothTowards(smoothed, 1.0f, 0.12f, 1.0f / 60.0f);
	bool smoothing = smoothed > 0.7f && smoothed < 0.95f;
	bool pass = coast && full && declutched && blended && missingOff && missingOn && smoothing;
	printf("load: coast %s full %s clutch %s blend %s fallbacks %s smoothing %.3f -> %s\n",
		coast ? "ok" : "bad", full ? "ok" : "bad", declutched ? "ok" : "bad", blended ? "ok" : "bad",
		missingOff && missingOn ? "ok" : "bad", smoothed, pass ? "PASS" : "FAIL");
	return pass;
}

static bool MissingOffLoadGate()
{
	Profile profile;
	if (!ParseOne(MinimalProfileText(), profile)) {
		printf("missing off-load: parse failed -> FAIL\n");
		return false;
	}
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	Controls controls = Steady(1500.0f);
	controls.throttle = 0;
	controls.torqueNorm = 0;
	for (int step = 0; step < 30; step++) mixer.Update(controls, frame);
	bool offSilent = !frame.voices[0].active && !frame.voices[1].active;
	float onGain = frame.voices[2].gain + frame.voices[3].gain;
	bool onCarries = onGain > 0.9f;
	bool pass = offSilent && onCarries;
	printf("missing off-load: off slots %s on-load gain %.3f -> %s\n",
		offSilent ? "idle" : "live", onGain, pass ? "PASS" : "FAIL");
	return pass;
}

static bool ShiftGate()
{
	bool outside = Near(ShiftAttenuation(-0.1f, 1.0f, 0.55f, 0.15f, 0.45f), 1.0f, 0.0001f)
		&& Near(ShiftAttenuation(1.0f, 1.0f, 0.55f, 0.15f, 0.45f), 1.0f, 0.0001f);
	bool attack = Near(ShiftAttenuation(0.075f, 1.0f, 0.55f, 0.15f, 0.45f), 0.775f, 0.001f);
	bool hold = Near(ShiftAttenuation(0.3f, 1.0f, 0.55f, 0.15f, 0.45f), 0.55f, 0.001f);
	bool release = Near(ShiftAttenuation(0.775f, 1.0f, 0.55f, 0.15f, 0.45f), 0.775f, 0.001f);

	Profile profile;
	ParseOne(MinimalProfileText("fShiftMinimumGain=0.55\n"), profile);
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	Controls controls = Steady(1500.0f);
	for (int step = 0; step < 10; step++) mixer.Update(controls, frame);
	float beforeShift = frame.voices[2].gain + frame.voices[3].gain;
	controls.shiftStarted = true;
	controls.shiftDuration = 0.30f;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	controls.shiftActive = true;
	controls.clutch = 0;
	mixer.Update(controls, frame);
	bool fallbackUp = frame.transients[kTransient_Shift].valid
		&& frame.transients[kTransient_Shift].shift == kShift_Up
		&& frame.transients[kTransient_Shift].path == nullptr;
	bool physicalLoad = Near(mixer.RawLoad(), 0.60f, 0.001f)
		&& Near(mixer.SmoothedLoad(), 0.60f, 0.001f);
	controls.shiftStarted = false;
	for (int step = 0; step < 6; step++) mixer.Update(controls, frame);
	float duringShift = frame.voices[2].gain + frame.voices[3].gain;
	bool fullLevel = Near(duringShift, beforeShift, 0.001f)
		&& Near(mixer.ShiftGain(), 1.0f, 0.001f);
	bool voicesAlive = frame.voices[2].active || frame.voices[3].active;

	controls.shiftStarted = true;
	controls.shiftActive = false;
	controls.sourceGear = 1;
	controls.pendingGear = 1;
	controls.shiftIsReversal = true;
	mixer.Update(controls, frame);
	bool reversal = frame.transients[kTransient_Shift].valid
		&& frame.transients[kTransient_Shift].shift == kShift_Reversal;

	Profile authored;
	bool authoredParsed = ParseOne(MinimalProfileText(
		"upshift.count=1\n"
		"upshift.0=Data\\Sound\\fx\\up.wav|0.4|1\n"), authored);
	Mixer authoredMixer;
	authoredMixer.Begin(&authored, false);
	for (int step = 0; step < 10; step++) authoredMixer.Update(Steady(1500.0f), frame);
	controls = Steady(1500.0f);
	controls.shiftStarted = true;
	controls.shiftDuration = 0.30f;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	authoredMixer.Update(controls, frame);
	bool authoredShot = authoredParsed && frame.transients[kTransient_Shift].valid
		&& frame.transients[kTransient_Shift].shift == kShift_Up
		&& frame.transients[kTransient_Shift].path != nullptr;

	bool pass = outside && attack && hold && release && fallbackUp && physicalLoad
		&& fullLevel && voicesAlive && reversal && authoredShot;
	printf("shift: envelope %s fallback %s authored %s physical-load %.2f level %.3f->%.3f gain %.2f alive %s reversal %s -> %s\n",
		outside && attack && hold && release ? "ok" : "bad",
		fallbackUp ? "up" : "bad", authoredShot ? "ok" : "bad",
		mixer.SmoothedLoad(), beforeShift, duringShift, mixer.ShiftGain(),
		voicesAlive ? "ok" : "bad",
		reversal ? "ok" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static bool StartupGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(
		"sSample.start=Data\\Sound\\fx\\start.wav\n"
		"fStartSeconds=2.0\n"), profile);
	Frame frame;
	Controls controls = Steady(1200.0f);
	Mixer running;
	running.Begin(&profile, false);
	running.Update(controls, frame);
	bool runningSilent = !frame.transients[kTransient_Lifecycle].valid;
	Mixer replaced;
	replaced.Begin(&profile, false, true, false);
	replaced.Update(controls, frame);
	bool replacementOwnsCue = !frame.transients[kTransient_Lifecycle].valid
		&& ActiveVoices(frame) > 0 && Near(VoiceGain(frame), 0, 0.0001f);

	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false, true);

	controls.retainedPlaying = router.RetainedPlaying();
	mixer.Update(controls, frame);
	router.Apply(frame);
	bool requested = frame.transients[kTransient_Lifecycle].valid
		&& frame.transients[kTransient_Lifecycle].retain;
	bool loopsPrewarmed = ActiveVoices(frame) > 0 && router.ActiveVoices() > 0
		&& Near(VoiceGain(frame), 0, 0.0001f);

	//the queued Play is not visible yet, an immediate false must not end the retained state
	fake.playing[kMaxVoices + kTransient_Lifecycle] = false;
	controls.retainedPlaying = router.RetainedPlaying();
	mixer.Update(controls, frame);
	router.Apply(frame);
	bool survivedEarlyFalse = !frame.releaseRetained;

	//a cold file can remain queued for most of the pending timeout; its measured
	//playback allowance starts only after the engine first reports it playing
	for (int step = 0; step < 90; step++) {
		controls.retainedPlaying = router.RetainedPlaying();
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	fake.playing[kMaxVoices + kTransient_Lifecycle] = true;
	for (int step = 0; step < 90; step++) {
		controls.retainedPlaying = router.RetainedPlaying();
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	bool coldStartHeld = !frame.releaseRetained
		&& router.RetainedPlaying();
	fake.playing[kMaxVoices + kTransient_Lifecycle] = false;
	controls.retainedPlaying = router.RetainedPlaying();
	mixer.Update(controls, frame);
	router.Apply(frame);
	bool released = frame.releaseRetained;
	mixer.NotifyEngineRunning();
	for (int step = 0; step < 10; step++) {
		controls.retainedPlaying = router.RetainedPlaying();
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	bool loopsRunning = router.ActiveVoices() > 0;
	bool requestedOnce = fake.AcquireCount("Data\\Sound\\fx\\start.wav") == 1;

	//a one-shot that never reports playing is released by the measured-duration timeout
	Mixer stuck;
	stuck.Begin(&profile, false, true);
	FakeDevice stuckFake;
	VoiceRouter stuckRouter;
	stuckRouter.Configure(MakeDevice(stuckFake));
	Frame stuckFrame;
	Controls stuckControls = Steady(1200.0f);
	bool timedOut = false;
	float elapsed = 0;
	for (int step = 0; step < 400 && !timedOut; step++) {
		stuckControls.retainedPlaying = false;
		stuck.Update(stuckControls, stuckFrame);
		stuckRouter.Apply(stuckFrame);
		elapsed += stuckControls.dt;
		if (stuckFrame.releaseRetained) timedOut = true;
	}
	bool timeoutBounded = timedOut && elapsed > 2.0f && elapsed < 3.2f;

	bool pass = runningSilent && replacementOwnsCue && requested && loopsPrewarmed
		&& survivedEarlyFalse && coldStartHeld
		&& released && loopsRunning && requestedOnce && timeoutBounded;
	printf("startup: running-begin %s replacement %s requested %s prewarmed %s early-false %s held %s "
		"released %s loops %s once %s timeout %.2fs -> %s\n",
		runningSilent ? "silent" : "bad", replacementOwnsCue ? "owns-cue" : "bad",
		requested ? "ok" : "bad",
		loopsPrewarmed ? "muted" : "bad", survivedEarlyFalse ? "ok" : "bad",
		coldStartHeld ? "cold-start" : "bad", released ? "ok" : "bad",
		loopsRunning ? "ok" : "bad", requestedOnce ? "ok" : "bad",
		elapsed, pass ? "PASS" : "FAIL");
	return pass;
}

static bool IdleBoostGate()
{
	Profile profile;
	bool parsed = ParseOne(MinimalProfileText(
		"fEngineOnLoadGain=0.1\n"
		"fIdleBoostDb=20\n"
		"fIdleBoostStartRPM=800\n"
		"fIdleBoostEndRPM=1600\n"), profile);
	float atIdle = parsed ? IdleBoostGain(profile, 800.0f) : 0;
	float midway = parsed ? IdleBoostGain(profile, 1200.0f) : 0;
	float ended = parsed ? IdleBoostGain(profile, 1600.0f) : 0;

	Mixer mixer;
	mixer.Begin(parsed ? &profile : nullptr, false);
	Frame frame;
	for (int step = 0; step < 10; step++) mixer.Update(Steady(800.0f), frame);
	float idleVoice = 0;
	for (int voice = 0; voice < kMaxVoices; voice++) idleVoice += frame.voices[voice].gain;
	for (int step = 0; step < 60; step++) mixer.Update(Steady(1600.0f), frame);
	float runningVoice = 0;
	for (int voice = 0; voice < kMaxVoices; voice++) runningVoice += frame.voices[voice].gain;

	ParseResult invalid;
	ParseProfileText(MinimalProfileText("fIdleBoostDb=10\n").c_str(), invalid);
	bool rejected = invalid.profiles.empty() && invalid.rejected.size() == 1
		&& invalid.rejected[0].reason == "idle-boost-invalid";
	bool curve = Near(atIdle, 10.0f, 0.01f) && Near(midway, 3.1623f, 0.01f)
		&& Near(ended, 1.0f, 0.001f);
	bool applied = idleVoice > 0.99f && Near(runningVoice, 0.1f, 0.01f);
	bool pass = parsed && curve && applied && rejected;
	printf("idle boost: curve %.2f/%.2f/%.2f voices %.2f/%.2f invalid %s -> %s\n",
		atIdle, midway, ended, idleVoice, runningVoice, rejected ? "rejected" : "accepted",
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool DeadbandGate()
{
	bool firstAlways = ShouldSubmitGain(0.5f, 0.5f, false, true);
	bool forced = ShouldSubmitGain(0.5f, 0.5f, true, false);
	bool tinyGain = !ShouldSubmitGain(0.500f, 0.505f, false, false);
	bool bigGain = ShouldSubmitGain(0.500f, 0.600f, false, false);
	bool mute = ShouldSubmitGain(0.5f, 0, false, false);
	bool unmute = ShouldSubmitGain(0, 0.5f, false, false);
	bool bothMuted = !ShouldSubmitGain(0, 0, false, false);
	bool tinySpeed = !ShouldSubmitSpeed(1.000f, 1.005f, false, false);
	bool bigSpeed = ShouldSubmitSpeed(1.000f, 1.020f, false, false);

	Profile profile;
	ParseOne(MinimalProfileText(), profile);
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 30; step++) {
		mixer.Update(Steady(1500.0f), frame);
		router.Apply(frame);
	}
	router.ResetCounters();
	for (int step = 0; step < 60; step++) {
		mixer.Update(Steady(1500.0f), frame);
		router.Apply(frame);
	}
	unsigned steady = router.Submissions();
	bool quiet = steady < 12;

	bool pass = firstAlways && forced && tinyGain && bigGain && mute && unmute && bothMuted
		&& tinySpeed && bigSpeed && quiet;
	printf("dead-bands: gain %s speed %s endpoints %s steady submissions %u/60 frames -> %s\n",
		tinyGain && bigGain ? "ok" : "bad", tinySpeed && bigSpeed ? "ok" : "bad",
		firstAlways && forced && mute && unmute ? "ok" : "bad", steady, pass ? "PASS" : "FAIL");
	return pass;
}

static bool AcquireFailureGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(), profile);
	FakeDevice fake;
	fake.failPath = "Data\\Sound\\fx\\b.wav";
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 600; step++) {
		mixer.Update(Steady(1500.0f), frame);
		router.Apply(frame, 1.0f, 1.0f / 60.0f);
	}
	int attempts = fake.AcquireCount("Data\\Sound\\fx\\b.wav");
	int good = fake.AcquireCount("Data\\Sound\\fx\\a.wav");
	bool bounded = attempts == 4;
	bool othersUnaffected = good == 1;
	//a partial failure must still raise the signal that hands the engine back to legacy audio
	bool partialSignalled = router.ContinuousFailures() == (unsigned)attempts && router.ActiveVoices() > 0;

	//a one-off transient blip recovers within half a second via the fast first retry
	FakeDevice blip;
	blip.failPath = "Data\\Sound\\fx\\a.wav";
	VoiceRouter routerBlip;
	routerBlip.Configure(MakeDevice(blip));
	Mixer mixerBlip;
	mixerBlip.Begin(&profile, false);
	Frame frameBlip;
	mixerBlip.Update(Steady(1000.0f), frameBlip);
	routerBlip.Apply(frameBlip, 1.0f, 1.0f / 60.0f);
	bool silentAfterBlip = routerBlip.ActiveVoices() == 0;
	blip.failPath.clear();
	for (int step = 0; step < 30; step++) {
		mixerBlip.Update(Steady(1000.0f), frameBlip);
		routerBlip.Apply(frameBlip, 1.0f, 1.0f / 60.0f);
	}
	bool recoveredBlip = silentAfterBlip && routerBlip.ActiveVoices() > 0
		&& blip.AcquireCount("Data\\Sound\\fx\\a.wav") == 2;

	//a two-second device outage recovers cleanly once the device returns
	FakeDevice outage2s;
	outage2s.failPath = "Data\\Sound\\fx\\a.wav";
	VoiceRouter router2s;
	router2s.Configure(MakeDevice(outage2s));
	Mixer mixer2s;
	mixer2s.Begin(&profile, false);
	Frame frame2s;
	for (int step = 0; step < 120; step++) {
		mixer2s.Update(Steady(1000.0f), frame2s);
		router2s.Apply(frame2s, 1.0f, 1.0f / 60.0f);
	}
	bool silentDuring2s = router2s.ActiveVoices() == 0;
	outage2s.failPath.clear();
	for (int step = 0; step < 600; step++) {
		mixer2s.Update(Steady(1000.0f), frame2s);
		router2s.Apply(frame2s, 1.0f, 1.0f / 60.0f);
	}
	bool recovered2s = silentDuring2s && router2s.ActiveVoices() > 0
		&& outage2s.AcquireCount("Data\\Sound\\fx\\a.wav") == 3;

	//a longer six-second outage spanning the slow backoff still recovers on the capped interval
	FakeDevice outage6s;
	outage6s.failPath = "Data\\Sound\\fx\\a.wav";
	VoiceRouter router6s;
	router6s.Configure(MakeDevice(outage6s));
	Mixer mixer6s;
	mixer6s.Begin(&profile, false);
	Frame frame6s;
	for (int step = 0; step < 360; step++) {
		mixer6s.Update(Steady(1000.0f), frame6s);
		router6s.Apply(frame6s, 1.0f, 1.0f / 60.0f);
	}
	bool silentDuring6s = router6s.ActiveVoices() == 0;
	outage6s.failPath.clear();
	for (int step = 0; step < 600; step++) {
		mixer6s.Update(Steady(1000.0f), frame6s);
		router6s.Apply(frame6s, 1.0f, 1.0f / 60.0f);
	}
	bool recovered6s = silentDuring6s && router6s.ActiveVoices() > 0
		&& outage6s.AcquireCount("Data\\Sound\\fx\\a.wav") == 4;
	bool pass = bounded && othersUnaffected && router.Failures() == (unsigned)attempts
		&& partialSignalled && recoveredBlip && recovered2s && recovered6s;
	printf("acquire failure: attempts %d over 600 frames, healthy voice %d, failures %u, "
		   "partial signal %s, blip/2s/6s recovery %s/%s/%s -> %s\n",
		attempts, good, router.Failures(), partialSignalled ? "raised" : "missing",
		recoveredBlip ? "ok" : "failed", recovered2s ? "ok" : "failed",
		recovered6s ? "ok" : "failed", pass ? "PASS" : "FAIL");
	return pass;
}

static bool PauseGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(), profile);
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	Controls controls = Steady(1500.0f);
	for (int step = 0; step < 30; step++) {
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	float runningGain = frame.voices[2].gain + frame.voices[3].gain;
	float rpmBefore = mixer.SmoothedRPM();

	Controls paused = controls;
	paused.paused = true;
	paused.rpm = 6000.0f;
	for (int step = 0; step < 10; step++) {
		mixer.Update(paused, frame);
		router.Apply(frame);
	}
	float pausedGain = frame.voices[2].gain + frame.voices[3].gain;
	bool muted = pausedGain <= 0.0001f;
	bool frozen = Near(mixer.SmoothedRPM(), rpmBefore, 0.001f);
	bool slotsKept = frame.voices[2].active && frame.voices[3].active;

	for (int step = 0; step < 10; step++) {
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	float resumedGain = frame.voices[2].gain + frame.voices[3].gain;
	bool restored = Near(resumedGain, runningGain, 0.02f);
	bool pass = muted && frozen && slotsKept && restored;
	printf("menu pause: running %.3f paused %.3f resumed %.3f frozen %s slots %s -> %s\n",
		runningGain, pausedGain, resumedGain, frozen ? "ok" : "bad", slotsKept ? "ok" : "bad",
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool TeardownGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(
		"sSample.shutdown=Data\\Sound\\fx\\stop.wav\n"
		"fShutdownSeconds=1.0\n"), profile);
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	Controls controls = Steady(1500.0f);
	for (int step = 0; step < 30; step++) {
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	int liveBefore = router.ActiveVoices();

	mixer.RequestStop();
	mixer.RequestStop();
	bool shutdownPlayed = false;
	bool finished = false;
	for (int step = 0; step < 400 && !finished; step++) {
		controls.retainedPlaying = router.RetainedPlaying();
		mixer.Update(controls, frame);
		router.Apply(frame);
		if (frame.transients[kTransient_Lifecycle].valid
			&& frame.transients[kTransient_Lifecycle].path
			&& strstr(frame.transients[kTransient_Lifecycle].path, "stop.wav")) {
			shutdownPlayed = true;
			fake.playing[kMaxVoices + kTransient_Lifecycle] = false;
		}
		if (frame.sessionFinished) finished = true;
	}
	int liveAfter = router.ActiveVoices();
	bool shutdownOnce = fake.AcquireCount("Data\\Sound\\fx\\stop.wav") == 1;
	router.StopAll();
	int afterHardStop = router.ActiveVoices();

	//an immediate teardown from any state must leave nothing owned
	Mixer hard;
	hard.Begin(&profile, false);
	VoiceRouter hardRouter;
	FakeDevice hardFake;
	hardRouter.Configure(MakeDevice(hardFake));
	Frame hardFrame;
	for (int step = 0; step < 10; step++) {
		hard.Update(Steady(1500.0f), hardFrame);
		hardRouter.Apply(hardFrame);
	}
	hardRouter.StopAll();
	hard.Reset();
	bool hardClean = hardRouter.ActiveVoices() == 0 && !hard.Active();

	bool pass = liveBefore > 0 && shutdownPlayed && shutdownOnce && finished && liveAfter == 0
		&& afterHardStop == 0 && hardClean;
	printf("teardown: live %d -> %d, shutdown %s/once %s finished %s hard stop %s -> %s\n",
		liveBefore, liveAfter, shutdownPlayed ? "ok" : "bad", shutdownOnce ? "ok" : "bad",
		finished ? "ok" : "bad",
		hardClean ? "ok" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static bool DismountAudioGate()
{
	bool pass = true;
	for (int scenario = 0; scenario < 5; scenario++) {
		bool hasShutdown = scenario != 1 && scenario != 4;
		Profile profile;
		ParseOne(MinimalProfileText(hasShutdown
			? "sSample.shutdown=Data\\Sound\\fx\\stop.wav\nfShutdownSeconds=8.0\n" : ""), profile);
		FakeDevice fake;
		if (scenario == 3) fake.failPath = "Data\\Sound\\fx\\stop.wav";
		VoiceRouter router;
		router.Configure(MakeDevice(fake));
		Mixer mixer;
		mixer.Begin(&profile, false, scenario == 2);
		Frame frame;
		for (int step = 0; step < 30; step++) {
			mixer.Update(Steady(3000), frame);
			router.Apply(frame);
		}
		if (scenario == 4) mixer.NotifyCut();
		mixer.RequestStop();
		pass = pass && mixer.FadingOut();
		Controls tail;
		tail.dt = 1.0f / 60;
		tail.rpmValid = false;
		float elapsed = 0;
		int shutdownRequests = 0;
		while (mixer.FadingOut() && elapsed < 1) {
			tail.retainedPlaying = router.RetainedPlaying();
			mixer.Update(tail, frame);
			router.Apply(frame);
			elapsed += tail.dt;
			if (frame.transients[kTransient_Lifecycle].valid) shutdownRequests++;
		}
		//the exit may start when the loops are gone; a retained tail is not a seat lock
		pass = pass && !mixer.FadingOut()
			&& elapsed >= kPostDriveFadeSeconds - 0.001f && elapsed < 0.4f
			&& shutdownRequests == (hasShutdown ? 1 : 0);
		for (int slot = 0; slot < kMaxVoices; slot++)
			pass = pass && !fake.playing[slot] && !frame.voices[slot].active;
		if (hasShutdown) pass = pass && mixer.State() == kState_ShutdownWait;
		else pass = pass && mixer.State() == kState_Stopped;
		//normal StopDriving requests stop again after the actor clip, never replay it
		mixer.RequestStop();
		for (int step = 0; step < 1100; step++) {
			tail.retainedPlaying = router.RetainedPlaying();
			mixer.Update(tail, frame);
			router.Apply(frame);
			if (frame.transients[kTransient_Lifecycle].valid) shutdownRequests++;
		}
		mixer.RequestStop();
		mixer.Update(tail, frame);
		pass = pass && mixer.State() == kState_Stopped && !mixer.FadingOut()
			&& router.ActiveVoices() == 0 && !frame.transients[kTransient_Lifecycle].valid
			&& shutdownRequests == (hasShutdown ? 1 : 0);
		mixer.Begin(&profile, false);
		pass = pass && mixer.State() == kState_Running && !mixer.FadingOut();
	}
	printf("dismount audio: fade before exit, retained tail, no duplicate, crank/cut/missing asset -> %s\n",
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool CutGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(), profile);
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 30; step++) {
		mixer.Update(Steady(1500.0f), frame);
		router.Apply(frame);
	}
	mixer.NotifyCut();
	for (int step = 0; step < 30; step++) {
		mixer.Update(Steady(1500.0f), frame);
		router.Apply(frame);
	}
	bool silent = router.ActiveVoices() == 0;
	mixer.Begin(&profile, false);
	for (int step = 0; step < 10; step++) {
		mixer.Update(Steady(1500.0f), frame);
		router.Apply(frame);
	}
	bool restarted = router.ActiveVoices() > 0;
	bool pass = silent && restarted;
	printf("engine cut: faded %s restart %s -> %s\n",
		silent ? "ok" : "bad", restarted ? "ok" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static bool VoiceCapGate()
{
	std::string text = MinimalProfileText(
		"engine.off.count=3\n"
		"engine.off.0=1000|Data\\Sound\\fx\\oa.wav|1\n"
		"engine.off.1=2000|Data\\Sound\\fx\\ob.wav|1\n"
		"engine.off.2=4000|Data\\Sound\\fx\\oc.wav|1\n"
		"exhaust.off.count=2\n"
		"exhaust.off.0=1000|Data\\Sound\\fx\\xa.wav|1\n"
		"exhaust.off.1=4000|Data\\Sound\\fx\\xb.wav|1\n"
		"exhaust.on.count=2\n"
		"exhaust.on.0=1000|Data\\Sound\\fx\\ya.wav|1\n"
		"exhaust.on.1=4000|Data\\Sound\\fx\\yb.wav|1\n");
	Profile profile;
	if (!ParseOne(text, profile)) {
		printf("voice cap: parse failed -> FAIL\n");
		return false;
	}
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	int engineOnlyPeak = 0;
	for (int step = 0; step < 200; step++) {
		float rpm = 900.0f + (step % 100) * 35.0f;
		mixer.Update(Steady(rpm), frame);
		router.Apply(frame);
		if (router.ActiveVoices() > engineOnlyPeak) engineOnlyPeak = router.ActiveVoices();
	}
	router.StopAll();
	mixer.Begin(&profile, true);
	int exhaustPeak = 0;
	for (int step = 0; step < 200; step++) {
		float rpm = 900.0f + (step % 100) * 35.0f;
		mixer.Update(Steady(rpm), frame);
		router.Apply(frame);
		if (router.ActiveVoices() > exhaustPeak) exhaustPeak = router.ActiveVoices();
	}
	bool pass = engineOnlyPeak <= 4 && exhaustPeak <= 8 && exhaustPeak > engineOnlyPeak;
	printf("voice cap: engine peak %d exhaust peak %d -> %s\n",
		engineOnlyPeak, exhaustPeak, pass ? "PASS" : "FAIL");
	return pass;
}

static bool ControlRejectionGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(), profile);
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 30; step++) mixer.Update(Steady(1500.0f), frame);
	float rpm = mixer.SmoothedRPM();
	float load = mixer.SmoothedLoad();

	Controls bad = Steady(1500.0f);
	bad.rpm = NAN;
	bad.throttle = INFINITY;
	mixer.Update(bad, frame);
	bool held = Near(mixer.SmoothedRPM(), rpm, 0.001f) && Near(mixer.SmoothedLoad(), load, 0.001f);
	bad.dt = NAN;
	bad.rpm = 1500.0f;
	bad.throttle = 1.0f;
	mixer.Update(bad, frame);
	bool safeDt = std::isfinite(mixer.SmoothedRPM()) && std::isfinite(mixer.SmoothedLoad());
	bool gainsFinite = true;
	for (int voice = 0; voice < kMaxVoices; voice++)
		if (!std::isfinite(frame.voices[voice].gain) || !std::isfinite(frame.voices[voice].speed))
			gainsFinite = false;
	bool pass = held && safeDt && gainsFinite;
	printf("control rejection: held %s finite %s -> %s\n",
		held ? "ok" : "bad", safeDt && gainsFinite ? "ok" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static bool RuntimePathGate()
{
	struct Case
	{
		const char* path;
		const char* expected;
	};
	const Case cases[] = {
		{ "Data\\Sound\\fx\\drivables\\a.wav", nullptr },
		{ "", "path-empty" },
		{ "Data/Sound/fx/a.wav", "path-forward-slash" },
		{ "C:\\Data\\Sound\\a.wav", "path-absolute" },
		{ "\\Data\\Sound\\a.wav", "path-absolute" },
		{ "Data\\Sound\\..\\..\\a.wav", "path-escape" },
		{ "Sound\\fx\\a.wav", "path-not-data-sound" },
		{ "Data\\Sound\\fx\\a.ogg", "path-not-wav" },
	};
	bool pass = true;
	for (const Case& entry : cases) {
		std::string reason;
		bool ok = CheckRuntimePath(entry.path, reason);
		if (entry.expected == nullptr) {
			if (!ok) pass = false;
			continue;
		}
		if (ok || reason != entry.expected) {
			pass = false;
			printf("  %s expected %s got %s\n", entry.path, entry.expected,
				ok ? "accept" : reason.c_str());
		}
	}
	std::string longPath = "Data\\Sound\\fx\\";
	while (longPath.size() < kMaxPathChars) longPath += "a";
	longPath += ".wav";
	std::string reason;
	if (CheckRuntimePath(longPath, reason) || reason != "path-too-long") pass = false;
	printf("runtime paths: %d cases -> %s\n", (int)(sizeof(cases) / sizeof(cases[0])) + 1,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool CrankingGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(
		"sNodeBlend=switch\n"
		"sSample.start=Data\\Sound\\fx\\start.wav\n"
		"fStartSeconds=3.0\n"), profile);
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false, true);
	Frame frame;
	Controls controls;
	controls.dt = 1.0f / 60.0f;
	controls.rpmValid = false;
	controls.retainedPlaying = router.RetainedPlaying();
	mixer.Update(controls, frame);
	router.Apply(frame);
	bool startPlayed = frame.transients[kTransient_Lifecycle].valid
		&& frame.transients[kTransient_Lifecycle].retain
		&& fake.AcquireCount("Data\\Sound\\fx\\start.wav") == 1;
	bool prewarmedWhileCranking = ActiveVoices(frame) > 0 && router.ActiveVoices() > 0
		&& Near(VoiceGain(frame), 0, 0.0001f);

	//the ignition timer expires roughly a second later; preloading must remain inaudible
	for (int step = 0; step < 60; step++) {
		controls.retainedPlaying = router.RetainedPlaying();
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	bool stillMuted = router.ActiveVoices() > 0 && Near(VoiceGain(frame), 0, 0.0001f);
	int loopAcquisitions = 0;
	for (const FakeDevice::Call& call : fake.acquisitions)
		if (call.loop) loopAcquisitions++;

	mixer.NotifyEngineRunning();
	controls = Steady(700.0f);
	controls.retainedPlaying = router.RetainedPlaying();
	mixer.Update(controls, frame);
	router.Apply(frame);
	float earlyLoop = VoiceGain(frame);
	float earlyStart = fake.gain[kMaxVoices + kTransient_Lifecycle];
	for (int step = 0; step < 12; step++) {
		controls.retainedPlaying = router.RetainedPlaying();
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	float middleLoop = VoiceGain(frame);
	float middleStart = fake.gain[kMaxVoices + kTransient_Lifecycle];
	bool releasedByHandoff = false;
	for (int step = 0; step < 20; step++) {
		controls.retainedPlaying = router.RetainedPlaying();
		mixer.Update(controls, frame);
		router.Apply(frame);
		if (frame.releaseRetained) releasedByHandoff = true;
	}
	float finalLoop = VoiceGain(frame);
	bool loopsRunning = router.ActiveVoices() > 0;
	bool crossed = earlyLoop > 0 && middleLoop > earlyLoop && finalLoop > middleLoop
		&& earlyStart <= 1.0f && middleStart < earlyStart;
	bool releasedAfterHandoff = releasedByHandoff && !router.RetainedPlaying();
	int finalLoopAcquisitions = 0;
	for (const FakeDevice::Call& call : fake.acquisitions)
		if (call.loop) finalLoopAcquisitions++;
	bool loopsReused = loopAcquisitions == finalLoopAcquisitions;
	bool idleStayedResident = mixer.NodeSwaps() == 0;
	bool startNotRepeated = fake.AcquireCount("Data\\Sound\\fx\\start.wav") == 1;
	bool pass = startPlayed && prewarmedWhileCranking && stillMuted && loopsRunning
		&& crossed && releasedAfterHandoff && loopsReused && idleStayedResident
		&& startNotRepeated;
	printf("cranking: start %s prewarm %s crossfade %.2f/%.2f -> %.2f/%.2f -> %.2f "
		"release %s reuse %s idle-resident %s no repeat %s -> %s\n",
		startPlayed ? "ok" : "bad", prewarmedWhileCranking && stillMuted ? "muted" : "bad",
		earlyStart, earlyLoop, middleStart, middleLoop, finalLoop,
		releasedAfterHandoff ? "ok" : "bad", loopsReused ? "ok" : "bad",
		idleStayedResident ? "ok" : "bad",
		startNotRepeated ? "ok" : "bad",
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool EntryRampGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(), profile);
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	//settle mid-interval, then jump far enough that the entering node would otherwise appear mid-crossfade
	for (int step = 0; step < 30; step++) mixer.Update(Steady(1200.0f), frame);
	const char* before[kSlotsPerBank] = { frame.voices[2].path, frame.voices[3].path };
	float entryGain = -1.0f;
	const char* entering = nullptr;
	for (int step = 0; step < 60 && entryGain < 0; step++) {
		mixer.Update(Steady(3600.0f), frame);
		for (int slot = 2; slot < 4; slot++) {
			if (!frame.voices[slot].active) continue;
			bool known = frame.voices[slot].path == before[0] || frame.voices[slot].path == before[1];
			if (known) continue;
			entering = frame.voices[slot].path;
			entryGain = frame.voices[slot].gain;
			break;
		}
	}
	bool startsSilent = entering && entryGain >= 0 && entryGain < 0.02f;
	float settled = 0;
	for (int step = 0; step < 30; step++) {
		mixer.Update(Steady(3600.0f), frame);
		for (int slot = 2; slot < 4; slot++)
			if (frame.voices[slot].active && frame.voices[slot].path == entering)
				settled = frame.voices[slot].gain;
	}
	bool ramps = settled > entryGain;
	bool pass = startsSilent && ramps;
	printf("entry ramp: entering gain %.4f settles to %.3f -> %s\n",
		entryGain < 0 ? 0 : entryGain, settled, pass ? "PASS" : "FAIL");
	return pass;
}

static bool ReversalTieGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(), profile);
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	Controls controls = Steady(1500.0f);
	for (int step = 0; step < 10; step++) mixer.Update(controls, frame);

	controls.shiftStarted = true;
	controls.shiftDuration = 0.2f;
	controls.gear = 1;
	controls.pendingGear = 1;
	controls.shiftIsReversal = false;
	mixer.Update(controls, frame);
	bool tieSilent = !frame.transients[kTransient_Shift].valid;

	controls.shiftIsReversal = true;
	mixer.Update(controls, frame);
	bool fallbackReversal = frame.transients[kTransient_Shift].valid
		&& frame.transients[kTransient_Shift].shift == kShift_Reversal;

	Profile authored;
	bool authoredParsed = ParseOne(MinimalProfileText(
		"reversal.count=1\n"
		"reversal.0=Data\\Sound\\fx\\reverse.wav|0.6|1\n"), authored);
	Mixer authoredMixer;
	authoredMixer.Begin(&authored, false);
	for (int step = 0; step < 10; step++) authoredMixer.Update(Steady(1500.0f), frame);
	Controls authoredControls = Steady(1500.0f);
	authoredControls.shiftStarted = true;
	authoredControls.shiftDuration = 0.2f;
	authoredControls.gear = 1;
	authoredControls.pendingGear = 1;
	authoredControls.shiftIsReversal = true;
	authoredMixer.Update(authoredControls, frame);
	bool authoredReversal = authoredParsed && frame.transients[kTransient_Shift].valid
		&& frame.transients[kTransient_Shift].shift == kShift_Reversal
		&& frame.transients[kTransient_Shift].path
		&& !strcmp(frame.transients[kTransient_Shift].path, "Data\\Sound\\fx\\reverse.wav")
		&& Near(frame.transients[kTransient_Shift].gain, 0.6f, 0.001f);
	bool pass = tieSilent && fallbackReversal && authoredReversal;
	printf("reversal tie: unexplained tie %s fallback %s authored %s -> %s\n",
		tieSilent ? "silent" : "sounded", fallbackReversal ? "ok" : "bad",
		authoredReversal ? "ok" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static bool SourceRpmMapGate()
{
	//a 400-2078 diesel bank standing in for an 800-6300 physical model
	std::string text =
		"[AudioProfile.diesel]\n"
		"fPitchMinimum=0.75\n"
		"fPitchMaximum=1.35\n"
		"fRpmSmoothingSeconds=0\n"
		"fSourceIdleRPM=400\n"
		"fSourceRedlineRPM=2078\n"
		"fPhysicalIdleRPM=800\n"
		"fPhysicalRedlineRPM=6300\n"
		"engine.on.count=2\n"
		"engine.on.0=400|Data\\Sound\\fx\\d0.wav|1\n"
		"engine.on.1=2078|Data\\Sound\\fx\\d1.wav|1\n";
	Profile profile;
	if (!ParseOne(text, profile)) {
		printf("source rpm map: parse failed -> FAIL\n");
		return false;
	}
	bool maps = profile.MapsRPM();
	bool idle = Near(MapSourceRPM(profile, 800.0f), 400.0f, 0.5f);
	bool redline = Near(MapSourceRPM(profile, 6300.0f), 2078.0f, 0.5f);
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 30; step++) mixer.Update(Steady(6300.0f), frame);
	float topSpeed = 0;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active) topSpeed = frame.voices[slot].speed;
	//without the map this would pin at the 1.35 ceiling instead of playing the top node as recorded
	bool notPinned = Near(topSpeed, 1.0f, 0.02f);
	bool pass = maps && idle && redline && notPinned;
	printf("source rpm map: idle %s redline %s top-node pitch %.3f -> %s\n",
		idle ? "ok" : "bad", redline ? "ok" : "bad", topSpeed, pass ? "PASS" : "FAIL");
	return pass;
}

static bool DuplicateNodeGate()
{
	//the donors share their idle node between the off-load and on-load banks
	std::string text =
		"[AudioProfile.shared]\n"
		"fPitchMinimum=0.5\n"
		"fPitchMaximum=2.0\n"
		"fRpmSmoothingSeconds=0\n"
		"fLoadSmoothingSeconds=0\n"
		"fEngineMainGainDb=0\n"
		"fProfileBusTrimDb=0\n"
		"engine.off.count=2\n"
		"engine.off.0=1000|Data\\Sound\\fx\\idle.wav|1\n"
		"engine.off.1=3000|Data\\Sound\\fx\\off_hi.wav|1\n"
		"engine.on.count=2\n"
		"engine.on.0=1000|Data\\Sound\\fx\\idle.wav|1\n"
		"engine.on.1=3000|Data\\Sound\\fx\\on_hi.wav|1\n";
	Profile profile;
	if (!ParseOne(text, profile)) {
		printf("duplicate nodes: parse failed -> FAIL\n");
		return false;
	}
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	Controls controls = Steady(1000.0f);
	controls.throttle = 0.5f;
	controls.torqueNorm = 0.5f;
	for (int step = 0; step < 30; step++) {
		mixer.Update(controls, frame);
		router.Apply(frame);
	}
	int idleVoices = 0;
	float idleGain = 0;
	for (int voice = 0; voice < kMaxVoices; voice++) {
		if (!frame.voices[voice].active || !frame.voices[voice].path) continue;
		if (!strstr(frame.voices[voice].path, "idle.wav")) continue;
		idleVoices++;
		idleGain = frame.voices[voice].gain;
	}
	bool single = idleVoices == 1;
	bool acquiredOnce = fake.AcquireCount("Data\\Sound\\fx\\idle.wav") == 1;
	//the same file at two different reference RPMs is a different sound and must not merge
	std::string mismatch =
		"[AudioProfile.mismatch]\n"
		"fPitchMinimum=0.5\n"
		"fPitchMaximum=2.0\n"
		"fRpmSmoothingSeconds=0\n"
		"fLoadSmoothingSeconds=0\n"
		"engine.off.count=2\n"
		"engine.off.0=1000|Data\\Sound\\fx\\same.wav|1\n"
		"engine.off.1=4000|Data\\Sound\\fx\\off_hi.wav|1\n"
		"engine.on.count=2\n"
		"engine.on.0=1400|Data\\Sound\\fx\\same.wav|1\n"
		"engine.on.1=4000|Data\\Sound\\fx\\on_hi.wav|1\n";
	Profile second;
	ParseOne(mismatch, second);
	Mixer other;
	other.Begin(&second, false);
	Frame otherFrame;
	Controls mid = Steady(1200.0f);
	mid.throttle = 0.5f;
	mid.torqueNorm = 0.5f;
	for (int step = 0; step < 30; step++) other.Update(mid, otherFrame);
	int sameFileVoices = 0;
	for (int voice = 0; voice < kMaxVoices; voice++)
		if (otherFrame.voices[voice].active && otherFrame.voices[voice].path
			&& strstr(otherFrame.voices[voice].path, "same.wav")) sameFileVoices++;
	bool mismatchKept = sameFileVoices == 2;
	//the merged voice carries both banks' weight rather than losing the quieter one
	bool carriesBoth = idleGain > 0.9f;
	bool pass = single && acquiredOnce && carriesBoth && mismatchKept;
	printf("duplicate nodes: idle voices %d acquired %d merged gain %.3f, "
		"mismatched reference voices %d -> %s\n",
		idleVoices, fake.AcquireCount("Data\\Sound\\fx\\idle.wav"), idleGain, sameFileVoices,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool InactiveHoldGate()
{
	//a mapped diesel bank: feeding the mixer's own donor RPM back in would map it twice
	std::string text =
		"[AudioProfile.diesel]\n"
		"fPitchMinimum=0.75\n"
		"fPitchMaximum=1.35\n"
		"fRpmSmoothingSeconds=0.08\n"
		"fSourceIdleRPM=400\n"
		"fSourceRedlineRPM=2000\n"
		"fPhysicalIdleRPM=800\n"
		"fPhysicalRedlineRPM=6300\n"
		"engine.on.count=2\n"
		"engine.on.0=400|Data\\Sound\\fx\\d0.wav|1\n"
		"engine.on.1=2000|Data\\Sound\\fx\\d1.wav|1\n";
	Profile profile;
	ParseOne(text, profile);
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 60; step++) mixer.Update(Steady(6300.0f), frame);
	float driving = mixer.SmoothedRPM();

	Controls inactive;
	inactive.dt = 1.0f / 60.0f;
	inactive.rpmValid = false;
	for (int step = 0; step < 30; step++) mixer.Update(inactive, frame);
	bool held = Near(mixer.SmoothedRPM(), driving, 1.0f);

	//cranking must seed from the first real physical reading, not from zero
	Mixer crank;
	crank.Begin(&profile, false, true);
	Frame crankFrame;
	for (int step = 0; step < 60; step++) crank.Update(inactive, crankFrame);
	crank.NotifyEngineRunning();
	crank.Update(Steady(3400.0f), crankFrame);
	float seeded = crank.SmoothedRPM();
	bool seededRight = Near(seeded, MapSourceRPM(profile, 3400.0f), 1.0f);
	bool pass = held && seededRight;
	printf("inactive hold: driving %.0f held %.0f, crank seed %.0f expected %.0f -> %s\n",
		driving, mixer.SmoothedRPM(), seeded, MapSourceRPM(profile, 3400.0f), pass ? "PASS" : "FAIL");
	return pass;
}

static bool CrossfadeWidthGate()
{
	bool full = Near(NarrowBlend(0.2f, 1.0f), 0.2f, 0.0001f);
	bool narrowLow = Near(NarrowBlend(0.2f, 0.4f), 0, 0.0001f);
	bool narrowHigh = Near(NarrowBlend(0.8f, 0.4f), 1.0f, 0.0001f);
	bool centre = Near(NarrowBlend(0.5f, 0.4f), 0.5f, 0.0001f);

	Profile profile;
	ParseOne(MinimalProfileText("fCrossfadeWidth=0.4\n"), profile);
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	//park a third of the way through the 1000-2000 interval, where a full blend would beat
	for (int step = 0; step < 40; step++) mixer.Update(Steady(1300.0f), frame);
	int audible = 0;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active && frame.voices[slot].gain > 0.01f) audible++;
	bool single = audible == 1;
	bool pass = full && narrowLow && narrowHigh && centre && single;
	printf("crossfade width: remap %s parked audible voices %d -> %s\n",
		full && narrowLow && narrowHigh && centre ? "ok" : "bad", audible, pass ? "PASS" : "FAIL");
	return pass;
}

static bool SwitchModeGate()
{
	Profile profile;
	ParseOne(MinimalProfileText("sNodeBlend=switch\n"), profile);
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	//parked anywhere in an interval, exactly one node may be audible
	int worstAudible = 0;
	for (int rpm = 1050; rpm <= 3900; rpm += 50) {
		for (int step = 0; step < 40; step++) mixer.Update(Steady((float)rpm), frame);
		int audible = 0;
		for (int slot = 2; slot < 4; slot++)
			if (frame.voices[slot].active && frame.voices[slot].gain > 0.01f) audible++;
		if (audible > worstAudible) worstAudible = audible;
	}
	bool singleWhenParked = worstAudible == 1;

	//the swap itself still crossfades rather than cutting
	Mixer swap;
	swap.Begin(&profile, false);
	Frame swapFrame;
	for (int step = 0; step < 40; step++) swap.Update(Steady(1200.0f), swapFrame);
	bool sawBoth = false;
	int swapFrames = (int)((kNodeDwellSeconds + kSwapFadeSeconds) * 60.0f) + 4;
	for (int step = 0; step < swapFrames; step++) {
		swap.Update(Steady(1980.0f), swapFrame);
		int audible = 0;
		for (int slot = 2; slot < 4; slot++)
			if (swapFrame.voices[slot].active && swapFrame.voices[slot].gain > 0.01f) audible++;
		if (audible == 2) sawBoth = true;
	}
	//dither across an interval midpoint, where the swap actually happens
	Mixer dither;
	dither.Begin(&profile, false);
	Frame ditherFrame;
	for (int step = 0; step < 40; step++) dither.Update(Steady(1500.0f), ditherFrame);
	int before = 0;
	for (int slot = 2; slot < 4; slot++)
		if (ditherFrame.voices[slot].active) before++;
	const char* held = nullptr;
	for (int slot = 2; slot < 4; slot++)
		if (ditherFrame.voices[slot].active && ditherFrame.voices[slot].gain > 0.5f)
			held = ditherFrame.voices[slot].path;
	int swaps = 0;
	for (int step = 0; step < 120; step++) {
		dither.Update(Steady(step % 2 ? 1560.0f : 1440.0f), ditherFrame);
		for (int slot = 2; slot < 4; slot++)
			if (ditherFrame.voices[slot].active && ditherFrame.voices[slot].gain > 0.5f
				&& ditherFrame.voices[slot].path != held) {
				swaps++;
				held = ditherFrame.voices[slot].path;
			}
	}
	bool midpointGuarded = swaps == 0;
	(void)before;
	//a fast sweep must never leave a voice stretched past the pitch bounds
	Mixer sweep;
	sweep.Begin(&profile, false);
	Frame sweepFrame;
	int pinnedRun = 0, worstRun = 0;
	for (int step = 0; step < 240; step++) {
		float rpm = 1000.0f + (step % 60) * 50.0f;
		sweep.Update(Steady(rpm), sweepFrame);
		//only the dominant voice matters, a departing one is already fading out
		int loudest = -1;
		for (int slot = 2; slot < 4; slot++)
			if (sweepFrame.voices[slot].active
				&& (loudest < 0 || sweepFrame.voices[slot].gain > sweepFrame.voices[loudest].gain))
				loudest = slot;
		bool nowPinned = false;
		if (loudest >= 0 && sweepFrame.voices[loudest].gain > 0.01f) {
			float speed = sweepFrame.voices[loudest].speed;
			nowPinned = speed <= 0.5001f || speed >= 1.9999f;
		}
		pinnedRun = nowPinned ? pinnedRun + 1 : 0;
		if (pinnedRun > worstRun) worstRun = pinnedRun;
	}
	//a swap fade may briefly hand the frame to a departing voice, sustained pinning may not happen
	bool neverPinned = worstRun <= (int)(kSwapFadeSeconds * 60.0f) + 2;
	bool pass = singleWhenParked && sawBoth && midpointGuarded && neverPinned;
	printf("switch mode: parked voices %d, swap crossfades %s, midpoint dither swaps %d, "
		"longest pinned run %d frames -> %s\n",
		worstAudible, sawBoth ? "yes" : "no", swaps, worstRun, pass ? "PASS" : "FAIL");
	return pass;
}

//every engine voice leaves through a zero frame, nodes do not ping-pong on a bumpy climb and a
//node shared by both load banks keeps its voice when one bank lets go
static bool SwapContinuityGate()
{
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Frame frame;
	frame.voices[0].active = true;
	frame.voices[0].path = "loop.wav";
	frame.voices[0].gain = 0.5f;
	router.Apply(frame);
	frame.voices[0] = Voice();
	router.Apply(frame);
	int drainSlot = -1;
	for (int slot = kMaxSlots; slot < kDeviceSlots; slot++)
		if (fake.playing[slot]) drainSlot = slot;
	bool zeroedFirst = drainSlot >= 0 && fake.gain[drainSlot] == 0 && fake.stops == 0;
	router.SettleDrains();
	bool heldAFrame = drainSlot >= 0 && fake.playing[drainSlot];
	router.Apply(frame);
	bool drained = drainSlot >= 0 && !fake.playing[drainSlot] && fake.audibleStops == 0
		&& router.Drains() == 1 && router.AudibleCuts() == 0 && router.PendingDrains() == 0;

	const char* text =
		"[AudioProfile.climb]\n"
		"sNodeBlend=switch\n"
		"fPitchMinimum=0.75\n"
		"fPitchMaximum=1.35\n"
		"fRpmSmoothingSeconds=0.08\n"
		"fLoadSmoothingSeconds=0\n"
		"fEngineMainGainDb=0\n"
		"fProfileBusTrimDb=0\n"
		"engine.off.count=5\n"
		"engine.off.0=800|Data\\Sound\\fx\\shared.wav|1\n"
		"engine.off.1=1400|Data\\Sound\\fx\\f1.wav|1\n"
		"engine.off.2=1800|Data\\Sound\\fx\\f2.wav|1\n"
		"engine.off.3=2600|Data\\Sound\\fx\\f3.wav|1\n"
		"engine.off.4=3700|Data\\Sound\\fx\\f4.wav|1\n"
		"engine.on.count=4\n"
		"engine.on.0=800|Data\\Sound\\fx\\shared.wav|1\n"
		"engine.on.1=1500|Data\\Sound\\fx\\n1.wav|1\n"
		"engine.on.2=2300|Data\\Sound\\fx\\n2.wav|1\n"
		"engine.on.3=3600|Data\\Sound\\fx\\n3.wav|1\n";
	Profile profile;
	if (!ParseOne(text, profile)) {
		printf("swap continuity: parse failed -> FAIL\n");
		return false;
	}
	struct Climb { int returns = 0; int audibleStops = 0; unsigned cuts = 0; unsigned starts = 0; int shared = 0; };
	auto climb = [&](float wobble, float wobbleHz) {
		FakeDevice climbFake;
		VoiceRouter climbRouter;
		climbRouter.Configure(MakeDevice(climbFake));
		Mixer mixer;
		mixer.Begin(&profile, false);
		Frame climbFrame;
		const float hz = 74.0f;
		Climb result;
		std::string dominant, previous;
		float lastChange = -1.0f;
		for (int step = 0; step < (int)(20.0f * hz); step++) {
			float t = step / hz;
			float rpm = (800.0f + 150.0f * t) * (1.0f + wobble * sinf(6.2832f * wobbleHz * t));
			Controls controls = Steady(rpm, 1.0f / hz);
			controls.throttle = 0.5f;
			controls.torqueNorm = 0.5f;
			mixer.Update(controls, climbFrame);
			climbRouter.Apply(climbFrame);
			int loudest = -1;
			for (int slot = 0; slot < kMaxVoices; slot++)
				if (climbFrame.voices[slot].active
					&& (loudest < 0 || climbFrame.voices[slot].gain > climbFrame.voices[loudest].gain))
					loudest = slot;
			std::string now = loudest >= 0 ? climbFrame.voices[loudest].path : "";
			if (now != dominant) {
				if (now == previous && t - lastChange < 0.5f) result.returns++;
				previous = dominant;
				dominant = now;
				lastChange = t;
			}
		}
		result.audibleStops = climbFake.audibleStops;
		result.cuts = climbRouter.AudibleCuts();
		result.starts = climbRouter.AudibleStarts();
		result.shared = climbFake.AcquireCount("Data\\Sound\\fx\\shared.wav");
		return result;
	};
	//a 5% wobble at 3 Hz made the old coverage pick ping-pong, a 3% one at 6 Hz split the shared node
	Climb bumpy = climb(0.05f, 3.0f);
	Climb fine = climb(0.03f, 6.0f);
	bool noPingPong = bumpy.returns == 0;
	bool clean = bumpy.audibleStops + fine.audibleStops == 0 && bumpy.cuts + fine.cuts == 0
		&& bumpy.starts + fine.starts == 0;
	bool sharedOnce = fine.shared == 1;
	bool pass = zeroedFirst && heldAFrame && drained && noPingPong && clean && sharedOnce;
	printf("swap continuity: zero before stop %s, bumpy climb returns %d, audible stops %d cuts %u starts %u, "
		"shared node acquired %d -> %s\n", zeroedFirst && heldAFrame && drained ? "yes" : "no", bumpy.returns,
		bumpy.audibleStops + fine.audibleStops, bumpy.cuts + fine.cuts, bumpy.starts + fine.starts,
		fine.shared, pass ? "PASS" : "FAIL");
	return pass;
}

static bool ShiftOverlapAtRate(float hz, float& overlap)
{
	const char* text =
		"[AudioProfile.overlap]\n"
		"sVehicleProfile=Vehicle13\n"
		"sNodeBlend=switch\n"
		"sCrossfadeCurve=linear\n"
		"sLoadCrossfadeCurve=linear\n"
		"fProfileBusTrimDb=0\n"
		"fEngineMainGainDb=0\n"
		"fPitchMinimum=0.75\n"
		"fPitchMaximum=1.35\n"
		"fRpmSmoothingSeconds=0\n"
		"fLoadSmoothingSeconds=0\n"
		"engine.on.count=3\n"
		"engine.on.0=3000|Data\\Sound\\fx\\o0.wav|1\n"
		"engine.on.1=4000|Data\\Sound\\fx\\o1.wav|1\n"
		"engine.on.2=5000|Data\\Sound\\fx\\o2.wav|1\n";
	Profile profile;
	if (!ParseOne(text, profile)) return false;
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	float dt = 1.0f / hz;
	for (int step = 0; step < (int)hz; step++) mixer.Update(Steady(5000.0f, dt), frame);
	Controls controls = Steady(5000.0f, dt);
	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0;
	controls.shiftDuration = 0.30f;
	controls.shiftTargetRPM = 3300.0f;
	controls.shiftTargetValid = true;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	mixer.Update(controls, frame);
	controls.shiftStarted = false;
	overlap = 0;
	for (float elapsed = dt; elapsed <= controls.shiftDuration; elapsed += dt) {
		controls.shiftProgress = elapsed / controls.shiftDuration;
		controls.rpm = 5000.0f + (3600.0f - 5000.0f) * controls.shiftProgress;
		mixer.Update(controls, frame);
		int audible = 0;
		for (int slot = 2; slot < 4; slot++)
			if (frame.voices[slot].active && frame.voices[slot].gain > kRepresentabilityFloor)
				audible++;
		if (audible == 2) overlap += dt;
	}
	return mixer.NodeSwaps() == 1 && overlap <= kSwapFadeSeconds + dt;
}

static bool ShiftOverlapGate()
{
	const float rates[] = { 30, 60, 75, 120 };
	float worst = 0;
	bool pass = true;
	for (float rate : rates) {
		float overlap = 0;
		if (!ShiftOverlapAtRate(rate, overlap)) pass = false;
		if (overlap > worst) worst = overlap;
	}
	printf("shift overlap: %.0f ms worst at 30/60/75/120 Hz -> %s\n",
		worst * 1000.0f, pass ? "PASS" : "FAIL");
	return pass;
}

static bool ShiftLockGate()
{
	const char* text =
		"[AudioProfile.lock]\n"
		"sVehicleProfile=Vehicle13\n"
		"sNodeBlend=switch\n"
		"sCrossfadeCurve=linear\n"
		"sLoadCrossfadeCurve=linear\n"
		"fProfileBusTrimDb=0\n"
		"fEngineMainGainDb=0\n"
		"fPitchMinimum=0.75\n"
		"fPitchMaximum=1.35\n"
		"fRpmSmoothingSeconds=0\n"
		"fLoadSmoothingSeconds=0\n"
		"engine.on.count=5\n"
		"engine.on.0=2515|Data\\Sound\\fx\\l0.wav|1\n"
		"engine.on.1=2894|Data\\Sound\\fx\\l1.wav|1\n"
		"engine.on.2=3580|Data\\Sound\\fx\\l2.wav|1\n"
		"engine.on.3=4806|Data\\Sound\\fx\\l3.wav|1\n"
		"engine.on.4=5900|Data\\Sound\\fx\\l4.wav|1\n";
	Profile profile;
	if (!ParseOne(text, profile)) return false;
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 60; step++) mixer.Update(Steady(3300.0f), frame);
	for (int step = 1; step <= 60; step++)
		mixer.Update(Steady(3300.0f + 1400.0f * step / 60.0f), frame);
	bool source = false;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active && frame.voices[slot].gain > 0.5f
			&& frame.voices[slot].path && strstr(frame.voices[slot].path, "l2.wav")) source = true;
	int before = mixer.NodeSwaps();
	Controls controls = Steady(4751.0f);
	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0.023f;
	controls.shiftDuration = 0.30f;
	controls.shiftTargetRPM = 2713.0f;
	controls.shiftTargetValid = true;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	mixer.Update(controls, frame);
	controls.shiftStarted = false;
	for (int step = 1; step <= 18; step++) {
		controls.shiftProgress = (float)step / 18.0f;
		controls.rpm = 4751.0f + (3346.0f - 4751.0f) * controls.shiftProgress;
		mixer.Update(controls, frame);
	}
	controls.shiftActive = false;
	controls.shiftProgress = 1.0f;
	mixer.Update(controls, frame);
	int swaps = mixer.NodeSwaps() - before;
	bool held = false;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active && frame.voices[slot].gain > 0.5f
			&& frame.voices[slot].path && strstr(frame.voices[slot].path, "l2.wav")) held = true;
	bool pass = source && swaps == 0 && held && !frame.sessionFallbackRequested;
	printf("shift lock: source %s swaps %d destination %s -> %s\n",
		source ? "l2" : "bad", swaps, held ? "l2" : "bad", pass ? "PASS" : "FAIL");
	return pass;
}

static float SmoothStepRef(float start, float end, float value)
{
	if (!(end > start)) return value >= end ? 1.0f : 0;
	float t = value - start;
	t /= end - start;
	if (t < 0) t = 0;
	if (t > 1.0f) t = 1.0f;
	return t * t * (3.0f - 2.0f * t);
}

static bool ShiftGlideGate()
{
	Profile profile;
	ParseOne(MinimalProfileText("sNodeBlend=switch\n"), profile);
	profile.rpmSmoothing = 0.08f;
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 120; step++) mixer.Update(Steady(3900.0f), frame);
	float captured = mixer.SmoothedRPM();
	int before = mixer.NodeSwaps();
	Controls controls = Steady(3900.0f);
	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0;
	controls.shiftTargetRPM = 0;
	controls.shiftTargetValid = false;
	controls.shiftDuration = 0.30f;
	controls.sourceGear = 2;
	controls.pendingGear = 3;
	mixer.Update(controls, frame);
	bool zeroTargetKeptSource = false;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active && frame.voices[slot].path
			&& strstr(frame.voices[slot].path, "c.wav")) zeroTargetKeptSource = true;
	bool heldAtStart = Near(mixer.SmoothedRPM(), captured, 0.001f);
	controls.shiftStarted = false;
	int maxSlots = 0;
	bool formula = true;
	float readyPhase = -1.0f;
	for (int step = 1; step <= 51; step++) {
		float progress = 0.85f * step / 51.0f;
		controls.shiftProgress = progress;
		controls.rpm = 3900.0f + (2200.0f - 3900.0f) * progress / 0.85f;
		controls.shiftTargetRPM = 2200.0f;
		controls.shiftTargetValid = true;
		mixer.Update(controls, frame);
		if (readyPhase < 0 && mixer.ShiftTargetReady()) readyPhase = progress;
		float glideStart = readyPhase > profile.shiftGlideStart ? readyPhase : profile.shiftGlideStart;
		float glide = SmoothStepRef(glideStart, profile.shiftGlideEnd, progress);
		float planned = captured + (2200.0f - captured) * glide;
		float settle = SmoothStepRef(0.65f, kShiftSettleEnd, progress);
		float expected = planned + (controls.rpm - planned) * settle;
		if (!Near(mixer.SmoothedRPM(), expected, 0.5f)) formula = false;
		int slots = 0;
		for (int slot = 2; slot < 4; slot++)
			if (frame.voices[slot].active && frame.voices[slot].gain > 0.01f) slots++;
		if (slots > maxSlots) maxSlots = slots;
	}
	for (int step = 0; step < 12; step++) mixer.Update(controls, frame);
	bool destination = false;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active && frame.voices[slot].gain > 0.5f
			&& frame.voices[slot].path && strstr(frame.voices[slot].path, "c.wav")) destination = true;
	int swaps = mixer.NodeSwaps() - before;
	controls.shiftActive = false;
	controls.shiftProgress = 1.0f;
	controls.rpm = 2200.0f;
	mixer.Update(controls, frame);
	bool exactCompletion = Near(mixer.SmoothedRPM(), 2200.0f, 0.001f);
	controls.rpm = 1000.0f;
	mixer.Update(controls, frame);
	bool smoothingRestored = mixer.SmoothedRPM() > 1000.0f && mixer.SmoothedRPM() < 2200.0f;
	bool pass = zeroTargetKeptSource && heldAtStart && formula && swaps == 0 && maxSlots <= 2
		&& destination && exactCompletion && smoothingRestored;
	printf("shift glide: zero-target source %s held %s formula %s swaps %d max slots %d destination %s smoothing %s -> %s\n",
		zeroTargetKeptSource ? "yes" : "no", heldAtStart ? "yes" : "no", formula ? "yes" : "no",
		swaps, maxSlots, destination ? "yes" : "no", smoothingRestored ? "yes" : "no",
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool GearRiseGate()
{
	const char* text =
		"[AudioProfile.gear_rise]\n"
		"sVehicleProfile=Vehicle13\n"
		"sNodeBlend=switch\n"
		"sCrossfadeCurve=linear\n"
		"sLoadCrossfadeCurve=linear\n"
		"fProfileBusTrimDb=0\n"
		"fEngineMainGainDb=0\n"
		"fPitchMinimum=0.75\n"
		"fPitchMaximum=1.35\n"
		"fRpmSmoothingSeconds=0.08\n"
		"fLoadSmoothingSeconds=0.12\n"
		"engine.on.count=11\n"
		"engine.on.0=1000|Data\\Sound\\fx\\g0.wav|1\n"
		"engine.on.1=1290|Data\\Sound\\fx\\g1.wav|1\n"
		"engine.on.2=1745|Data\\Sound\\fx\\g2.wav|1\n"
		"engine.on.3=2100|Data\\Sound\\fx\\g3.wav|1\n"
		"engine.on.4=2515|Data\\Sound\\fx\\g4.wav|1\n"
		"engine.on.5=2894|Data\\Sound\\fx\\g5.wav|1\n"
		"engine.on.6=3580|Data\\Sound\\fx\\g6.wav|1\n"
		"engine.on.7=4187|Data\\Sound\\fx\\g7.wav|1\n"
		"engine.on.8=4806|Data\\Sound\\fx\\g8.wav|1\n"
		"engine.on.9=5900|Data\\Sound\\fx\\g9.wav|1\n"
		"engine.on.10=7126|Data\\Sound\\fx\\g10.wav|1\n";
	Profile profile;
	if (!ParseOne(text, profile)) {
		printf("gear rise: parse failed -> FAIL\n");
		return false;
	}
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 60; step++) mixer.Update(Steady(4880.0f), frame);
	int before = mixer.NodeSwaps();
	Controls controls = Steady(4880.0f);
	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0;
	controls.shiftTargetRPM = 0;
	controls.shiftTargetValid = false;
	controls.shiftDuration = 0.30f;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	mixer.Update(controls, frame);
	bool zeroTargetKeptHigh = false;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active && frame.voices[slot].path
			&& strstr(frame.voices[slot].path, "g8.wav")) zeroTargetKeptHigh = true;

	controls.shiftStarted = false;
	bool representable = true;
	int maxSlots = 0;
	for (int step = 1; step <= 51; step++) {
		controls.shiftProgress = 0.85f * step / 51.0f;
		controls.rpm = 4880.0f + (3290.0f - 4880.0f) * controls.shiftProgress / 0.85f;
		controls.shiftTargetRPM = 2567.0f;
		controls.shiftTargetValid = true;
		controls.shiftTorqueScale = 0.2f + 0.8f * controls.shiftProgress;
		mixer.Update(controls, frame);
		int slots = 0;
		for (int slot = 2; slot < 4; slot++) {
			if (!frame.voices[slot].active || frame.voices[slot].gain <= kRepresentabilityFloor) continue;
			slots++;
			if (frame.voices[slot].speed <= profile.pitchMin
				|| frame.voices[slot].speed >= profile.pitchMax)
				representable = false;
		}
		if (slots > maxSlots) maxSlots = slots;
	}
	bool loadSettled = Near(mixer.SmoothedLoad(), mixer.RawLoad(), 0.001f);
	int landingSwaps = mixer.NodeSwaps() - before;

	controls.shiftActive = false;
	controls.shiftProgress = 1.0f;
	controls.rpm = 3290.0f;
	mixer.Update(controls, frame);
	bool landingExact = Near(mixer.SmoothedRPM(), 3290.0f, 0.001f);
	int afterLanding = mixer.NodeSwaps();
	for (int step = 1; step <= 90; step++) {
		controls.rpm = 3290.0f + (4880.0f - 3290.0f) * step / 90.0f;
		mixer.Update(controls, frame);
	}
	int riseSwaps = mixer.NodeSwaps() - afterLanding;

	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0;
	controls.shiftTargetRPM = 0;
	controls.shiftTargetValid = false;
	controls.sourceGear = 2;
	controls.pendingGear = 3;
	int secondBefore = mixer.NodeSwaps();
	mixer.Update(controls, frame);
	controls.shiftStarted = false;
	for (int step = 1; step <= 51; step++) {
		controls.shiftProgress = 0.85f * step / 51.0f;
		controls.rpm = 4880.0f + (3379.0f - 4880.0f) * controls.shiftProgress / 0.85f;
		controls.shiftTargetRPM = 2741.0f;
		controls.shiftTargetValid = true;
		mixer.Update(controls, frame);
		for (int slot = 2; slot < 4; slot++) {
			if (!frame.voices[slot].active || frame.voices[slot].gain <= kRepresentabilityFloor) continue;
			if (frame.voices[slot].speed <= profile.pitchMin
				|| frame.voices[slot].speed >= profile.pitchMax)
				representable = false;
		}
	}
	int secondSwaps = mixer.NodeSwaps() - secondBefore;
	bool landed = false;
	for (int slot = 2; slot < 4; slot++) {
		if (!frame.voices[slot].active || frame.voices[slot].gain <= 0.5f) continue;
		float speed = frame.voices[slot].speed;
		if (speed > profile.pitchMin && speed < profile.pitchMax) landed = true;
	}
	bool pass = zeroTargetKeptHigh && landingSwaps >= 1 && landingSwaps <= 2 && maxSlots <= 2
		&& representable && loadSettled && landingExact && riseSwaps <= 1
		&& secondSwaps <= 2 && landed && !frame.sessionFallbackRequested;
	printf("gear rise: zero-target %s landing swaps %d max slots %d pitch %s load %s exact %s rise swaps %d second %d landed %s -> %s\n",
		zeroTargetKeptHigh ? "held" : "bad", landingSwaps, maxSlots,
		representable ? "safe" : "clamped", loadSettled ? "exact" : "late",
		landingExact ? "yes" : "no", riseSwaps, secondSwaps, landed ? "yes" : "no",
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool ShiftTraverseGate()
{
	const char* text =
		"[AudioProfile.route]\n"
		"sVehicleProfile=Vehicle13\n"
		"sNodeBlend=switch\n"
		"sCrossfadeCurve=linear\n"
		"sLoadCrossfadeCurve=linear\n"
		"fProfileBusTrimDb=0\n"
		"fEngineMainGainDb=0\n"
		"fPitchMinimum=0.75\n"
		"fPitchMaximum=1.35\n"
		"fRpmSmoothingSeconds=0\n"
		"fLoadSmoothingSeconds=0\n"
		"engine.on.count=3\n"
		"engine.on.0=2000|Data\\Sound\\fx\\r0.wav|1\n"
		"engine.on.1=3000|Data\\Sound\\fx\\r1.wav|1\n"
		"engine.on.2=4000|Data\\Sound\\fx\\r2.wav|1\n";
	Profile profile;
	if (!ParseOne(text, profile)) {
		printf("shift traverse: parse failed -> FAIL\n");
		return false;
	}
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 10; step++) mixer.Update(Steady(2000.0f), frame);
	Controls controls = Steady(2000.0f, 1.0f / 120.0f);
	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0;
	controls.shiftDuration = 0.50f;
	controls.shiftTargetRPM = 0;
	controls.shiftTargetValid = false;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	mixer.Update(controls, frame);
	controls.shiftStarted = false;
	Controls lifecycle;
	lifecycle.dt = 1.0f / 60.0f;
	lifecycle.rpmValid = false;
	for (int step = 0; step < 10; step++) mixer.Update(lifecycle, frame);
	lifecycle.paused = true;
	for (int step = 0; step < 10; step++) mixer.Update(lifecycle, frame);
	bool lifecycleHeld = !mixer.ShiftTargetReady() && !mixer.ShiftTargetUnavailable()
		&& !frame.sessionFallbackRequested;
	int before = mixer.NodeSwaps();
	int maxSlots = 0;
	bool safe = true;
	for (int step = 1; step <= 102; step++) {
		controls.shiftProgress = 0.85f * step / 102.0f;
		controls.rpm = 2000.0f + 2000.0f * controls.shiftProgress;
		controls.shiftTargetRPM = 4000.0f;
		controls.shiftTargetValid = true;
		mixer.Update(controls, frame);
		int slots = 0;
		for (int slot = 2; slot < 4; slot++) {
			if (!frame.voices[slot].active || frame.voices[slot].gain <= kRepresentabilityFloor) continue;
			slots++;
			if (frame.voices[slot].speed < profile.pitchMin - 0.0001f
				|| frame.voices[slot].speed > profile.pitchMax + 0.0001f)
				safe = false;
		}
		if (slots > maxSlots) maxSlots = slots;
	}
	controls.shiftActive = false;
	controls.shiftProgress = 1.0f;
	controls.rpm = 4000.0f;
	mixer.Update(controls, frame);
	for (int step = 0; step < 30; step++) mixer.Update(Steady(4000.0f, 1.0f / 120.0f), frame);
	bool final = false;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active && frame.voices[slot].gain > 0.5f
			&& frame.voices[slot].path && strstr(frame.voices[slot].path, "r2.wav")) final = true;
	int swaps = mixer.NodeSwaps() - before;
	bool traverse = swaps >= 1 && swaps <= 2 && maxSlots <= 2 && safe && final
		&& !frame.sessionFallbackRequested;

	//a very short kickdown must stay alive and unclamped, never revert the session to legacy
	Mixer fast;
	fast.Begin(&profile, false);
	for (int step = 0; step < 10; step++) fast.Update(Steady(2000.0f), frame);
	controls = Steady(2000.0f, 1.0f / 120.0f);
	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0;
	controls.shiftDuration = 0.12f;
	controls.shiftTargetRPM = 0;
	controls.shiftTargetValid = false;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	fast.Update(controls, frame);
	controls.shiftStarted = false;
	bool fastAlive = true;
	for (int step = 1; step <= 14; step++) {
		controls.shiftProgress = fminf(1.0f, 0.10f + 0.90f * step / 14.0f);
		controls.rpm = 2000.0f + 2000.0f * controls.shiftProgress;
		controls.shiftTargetRPM = 4000.0f;
		controls.shiftTargetValid = true;
		fast.Update(controls, frame);
		if (frame.sessionFallbackRequested) fastAlive = false;
		for (int slot = 2; slot < 4; slot++) {
			if (!frame.voices[slot].active || frame.voices[slot].gain <= kRepresentabilityFloor) continue;
			if (frame.voices[slot].speed < profile.pitchMin - 0.0001f
				|| frame.voices[slot].speed > profile.pitchMax + 0.0001f)
				fastAlive = false;
		}
	}

	Mixer late;
	late.Begin(&profile, false);
	for (int step = 0; step < 10; step++) late.Update(Steady(2000.0f), frame);
	controls = Steady(2000.0f);
	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0;
	controls.shiftDuration = 0.50f;
	controls.shiftTargetRPM = 0;
	controls.shiftTargetValid = false;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	late.Update(controls, frame);
	controls.shiftStarted = false;
	controls.shiftProgress = 0.61f;
	controls.shiftTargetRPM = 4000.0f;
	controls.shiftTargetValid = true;
	late.Update(controls, frame);
	bool deadline = late.ShiftTargetUnavailable() && !late.ShiftTargetReady()
		&& !frame.sessionFallbackRequested;
	controls.shiftProgress = 0.70f;
	late.Update(controls, frame);
	deadline = deadline && late.ShiftTargetUnavailable() && !late.ShiftTargetReady();

	bool pass = lifecycleHeld && traverse && fastAlive && deadline;
	printf("shift traverse: lifecycle %s swaps %d max slots %d pitch %s final %s fast %s late target %s -> %s\n",
		lifecycleHeld ? "held" : "advanced",
		swaps, maxSlots, safe ? "safe" : "clamped", final ? "yes" : "no",
		fastAlive ? "alive" : "dead", deadline ? "ignored" : "accepted",
		pass ? "PASS" : "FAIL");
	return pass;
}

//replays the logged old_rusty_car 1->2 failure: clutch-out dips physical rpm toward the
//provisional sync target far below the landing, the provisional target itself rises to the landing
static bool ClutchDipAtRate(float hz, int& swaps, float& minAudible, bool& fallback,
	bool& clamped, bool& held, bool& converged)
{
	const char* text =
		"[AudioProfile.dip]\n"
		"sVehicleProfile=Vehicle13\n"
		"sNodeBlend=switch\n"
		"sCrossfadeCurve=linear\n"
		"sLoadCrossfadeCurve=linear\n"
		"fProfileBusTrimDb=0\n"
		"fEngineMainGainDb=0\n"
		"fPitchMinimum=0.75\n"
		"fPitchMaximum=1.35\n"
		"fRpmSmoothingSeconds=0.08\n"
		"fLoadSmoothingSeconds=0.12\n"
		"engine.on.count=6\n"
		"engine.on.0=760|Data\\Sound\\fx\\d0.wav|1\n"
		"engine.on.1=1188|Data\\Sound\\fx\\d1.wav|1\n"
		"engine.on.2=1942|Data\\Sound\\fx\\d2.wav|1\n"
		"engine.on.3=2283|Data\\Sound\\fx\\d3.wav|1\n"
		"engine.on.4=3491|Data\\Sound\\fx\\d4.wav|1\n"
		"engine.on.5=5000|Data\\Sound\\fx\\d5.wav|1\n";
	Profile profile;
	if (!ParseOne(text, profile)) return false;
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	float dt = 1.0f / hz;
	for (int step = 0; step < (int)(2.0f * hz); step++) mixer.Update(Steady(5085.0f, dt), frame);
	float captured = mixer.SmoothedRPM();
	int before = mixer.NodeSwaps();
	Controls controls = Steady(5085.0f, dt);
	controls.shiftStarted = true;
	controls.shiftActive = true;
	controls.shiftProgress = 0;
	controls.shiftDuration = 0.30f;
	controls.shiftTargetRPM = 0;
	controls.shiftTargetValid = false;
	controls.sourceGear = 1;
	controls.pendingGear = 2;
	mixer.Update(controls, frame);
	controls.shiftStarted = false;
	fallback = frame.sessionFallbackRequested;
	clamped = false;
	held = true;
	converged = true;
	minAudible = mixer.SmoothedRPM();
	bool ready = false;
	int steps = (int)ceilf(0.30f * hz);
	int tailRun = 0;
	for (int step = 1; step <= steps; step++) {
		float p = fminf(1.0f, (float)step * dt / 0.30f);
		controls.shiftProgress = p;
		controls.rpm = p < 0.5f ? 5085.0f + (2650.0f - 5085.0f) * (p / 0.5f)
			: 2650.0f + (3300.0f - 2650.0f) * ((p - 0.5f) / 0.5f);
		bool valid = p >= 0.10f;
		controls.shiftTargetRPM = valid ? 2090.0f + 1210.0f * p : 0;
		controls.shiftTargetValid = valid;
		controls.shiftTorqueScale = 0.2f + 0.8f * p;
		mixer.Update(controls, frame);
		if (frame.sessionFallbackRequested) fallback = true;
		if (!ready && !valid && !Near(mixer.SmoothedRPM(), captured, 1.0f)) held = false;
		if (valid) ready = true;
		if (ready && mixer.SmoothedRPM() < minAudible) minAudible = mixer.SmoothedRPM();
		if (p >= 0.87f && !Near(mixer.SmoothedRPM(), controls.rpm, 0.5f)) converged = false;
		//an outrun departing tail may sit on the bound while it leaves, the dominant voice never
		bool tailPinned = false;
		for (int slot = 2; slot < 4; slot++) {
			if (!frame.voices[slot].active || frame.voices[slot].gain <= kRepresentabilityFloor) continue;
			if (frame.voices[slot].speed > profile.pitchMin + 0.0001f
				&& frame.voices[slot].speed < profile.pitchMax - 0.0001f)
				continue;
			int other = slot == 2 ? 3 : 2;
			if (!frame.voices[other].active || frame.voices[other].gain <= frame.voices[slot].gain)
				clamped = true;
			tailPinned = true;
		}
		tailRun = tailPinned ? tailRun + 1 : 0;
		if (tailRun > (int)ceilf(kMinSwapFadeSeconds * hz)) clamped = true;
	}
	controls.shiftActive = false;
	controls.shiftProgress = 1.0f;
	controls.rpm = 3300.0f;
	mixer.Update(controls, frame);
	if (frame.sessionFallbackRequested) fallback = true;
	if (!Near(mixer.SmoothedRPM(), 3300.0f, 0.5f)) converged = false;
	swaps = mixer.NodeSwaps() - before;
	bool landed = false;
	for (int slot = 2; slot < 4; slot++)
		if (frame.voices[slot].active && frame.voices[slot].gain > 0.5f
			&& frame.voices[slot].path && strstr(frame.voices[slot].path, "d4.wav")) landed = true;
	return landed;
}

static bool ClutchDipGate()
{
	const float rates[] = { 30, 60, 120 };
	bool pass = true;
	int worstSwaps = 0;
	float worstMin = FLT_MAX;
	for (float rate : rates) {
		int swaps = 0;
		float minAudible = 0;
		bool fallback = false, clamped = false, held = false, converged = false;
		bool landed = ClutchDipAtRate(rate, swaps, minAudible, fallback, clamped, held, converged);
		if (!landed || fallback || clamped || !held || !converged || swaps < 1 || swaps > 2)
			pass = false;
		if (swaps > worstSwaps) worstSwaps = swaps;
		if (minAudible < worstMin) worstMin = minAudible;
		if (!(minAudible > 2900.0f)) pass = false;
	}
	printf("clutch dip: swaps %d min audible %.0f -> %s\n", worstSwaps, worstMin,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool BikeShiftGate(const Profile& profile, int hz, float entry, float target, float landing)
{
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	Controls controls = Steady(entry, 1.0f / hz);
	for (int i = 0; i < hz; ++i) mixer.Update(controls, frame);

	controls.sourceGear = 1;
	controls.pendingGear = 2;
	controls.shiftDuration = 0.16f;
	controls.shiftTargetRPM = target;
	float previous = mixer.SmoothedRPM();
	for (int i = 0; i * controls.dt < controls.shiftDuration; ++i) {
		controls.shiftStarted = i == 0;
		controls.shiftActive = true;
		controls.shiftTargetValid = i > 0;
		controls.shiftProgress = i * controls.dt / controls.shiftDuration;
		controls.rpm = entry + (landing - entry) * controls.shiftProgress;
		mixer.Update(controls, frame);
		if (mixer.SmoothedRPM() > previous + 0.1f || mixer.SmoothedRPM() < MapSourceRPM(profile, landing)) return false;
		previous = mixer.SmoothedRPM();
	}
	controls.shiftActive = false;
	controls.shiftProgress = 1;
	controls.rpm = landing;
	mixer.Update(controls, frame);
	return Near(mixer.SmoothedRPM(), MapSourceRPM(profile, landing), 0.1f);
}

static bool ShortStarterGate(const Profile& profile, int hz, int queueFrames)
{
	Mixer mixer;
	mixer.Begin(&profile, false, true);
	Frame frame;
	Controls controls;
	controls.dt = 1.0f / hz;
	controls.rpmValid = false;
	float previous = 0;
	bool overlapped = false;
	for (int i = 0; i < 2 * hz; ++i) {
		float elapsed = i * controls.dt;
		float played = (i - queueFrames) * controls.dt;
		if (elapsed >= 1.05f && !controls.rpmValid) {
			mixer.NotifyEngineRunning();
			controls.rpmValid = true;
			controls.rpm = profile.physicalIdleRPM;
		}
		controls.retainedPlaying = played >= 0 && played < profile.startSeconds;
		mixer.Update(controls, frame);
		float gain = VoiceGain(frame);
		if ((played < 0 && gain > 0) || gain + 0.001f < previous) return false;
		if (played >= profile.startSeconds && gain < 0.5f) return false;
		if (gain > 0 && controls.retainedPlaying && frame.retainedGainValid && frame.retainedGain > 0)
			overlapped = true;
		if (gain > 0 && !controls.rpmValid && profile.MapsRPM()
			&& !Near(mixer.SmoothedRPM(), profile.sourceIdleRPM, 0.1f)) return false;
		previous = gain;
	}
	return overlapped;
}

static bool DeployedRegistryGate()
{
	ParseResult result;
	if (!ParseProfileFile(g_registry.c_str(), result)) {
		printf("deployed registry: cannot read %s -> FAIL\n", g_registry.c_str());
		return false;
	}
	for (const Rejection& rejection : result.rejected)
		printf("  %s rejected: %s %s\n", rejection.profile.c_str(), rejection.reason.c_str(),
			rejection.field.c_str());
	int engineNodes = 0, exhaustNodes = 0, withStart = 0, withShutdown = 0;
	for (const Profile& profile : result.profiles) {
		engineNodes += (int)(profile.banks[kBank_EngineOff].size() + profile.banks[kBank_EngineOn].size());
		exhaustNodes += (int)(profile.banks[kBank_ExhaustOff].size() + profile.banks[kBank_ExhaustOn].size());
		if (!profile.startSample.empty()) withStart++;
		if (!profile.shutdownSample.empty()) withShutdown++;
	}
	bool pass = !result.profiles.empty() && result.rejected.empty();
	for (const Profile& profile : result.profiles) {
		if (profile.startSample.empty() || profile.startSeconds <= 0 || profile.startSeconds >= 1.05f) continue;
		for (int hz : {30, 60, 75, 144}) {
			for (int delay : {1, hz / 2}) {
				if (!ShortStarterGate(profile, hz, delay)) {
					printf("short starter: %s %d Hz queue %d frames -> FAIL\n", profile.id.c_str(), hz, delay);
					pass = false;
				}
			}
		}
	}
	const Profile* bike = FindProfile(result.profiles, "motorcycle");
	for (int hz : {30, 60, 75, 144}) {
		//first upshift rpm from the motorcycle and chariot drive logs
		bool motorcycle = bike && BikeShiftGate(*bike, hz, 5703, 4153, 5149);
		bool chariot = bike && BikeShiftGate(*bike, hz, 7148, 4135, 6445);
		printf("bike shift %d Hz: motorcycle %s chariot %s\n", hz, motorcycle ? "PASS" : "FAIL", chariot ? "PASS" : "FAIL");
		pass = pass && motorcycle && chariot;
	}
	const Profile* hotrod = FindProfile(result.profiles, "hotrod");
	bool hotrodTrace = false;
	int firstSwaps = -1, secondSwaps = -1;
	if (hotrod) {
		Mixer mixer;
		mixer.Begin(hotrod, false);
		Frame frame;
		for (int step = 0; step < 60; step++) mixer.Update(Steady(4875.0f), frame);
		Controls controls = Steady(4875.0f);
		controls.shiftStarted = true;
		controls.shiftActive = true;
		controls.shiftProgress = 0;
		controls.shiftDuration = 0.30f;
		controls.shiftTargetRPM = 0;
		controls.shiftTargetValid = false;
		controls.sourceGear = 1;
		controls.pendingGear = 2;
		int before = mixer.NodeSwaps();
		mixer.Update(controls, frame);
		controls.shiftStarted = false;
		for (int step = 1; step <= 51; step++) {
			controls.shiftProgress = 0.85f * step / 51.0f;
			controls.rpm = 4875.0f + (3290.0f - 4875.0f) * controls.shiftProgress / 0.85f;
			controls.shiftTargetRPM = 2567.0f;
			controls.shiftTargetValid = true;
			mixer.Update(controls, frame);
		}
		controls.shiftActive = false;
		controls.shiftProgress = 1.0f;
		controls.rpm = 3290.0f;
		mixer.Update(controls, frame);
		firstSwaps = mixer.NodeSwaps() - before;
		for (int step = 1; step <= 90; step++) {
			controls.rpm = 3290.0f + (4886.0f - 3290.0f) * step / 90.0f;
			mixer.Update(controls, frame);
		}
		before = mixer.NodeSwaps();
		controls.shiftStarted = true;
		controls.shiftActive = true;
		controls.shiftProgress = 0;
		controls.shiftTargetRPM = 0;
		controls.shiftTargetValid = false;
		controls.sourceGear = 2;
		controls.pendingGear = 3;
		mixer.Update(controls, frame);
		controls.shiftStarted = false;
		for (int step = 1; step <= 51; step++) {
			controls.shiftProgress = 0.85f * step / 51.0f;
			controls.rpm = 4886.0f + (3379.0f - 4886.0f) * controls.shiftProgress / 0.85f;
			controls.shiftTargetRPM = 2741.0f;
			controls.shiftTargetValid = true;
			mixer.Update(controls, frame);
		}
		secondSwaps = mixer.NodeSwaps() - before;
		//two active banks, at most two chained handoffs each on a near-window-width traverse
		hotrodTrace = firstSwaps >= 1 && firstSwaps <= 4 && secondSwaps <= 4
			&& mixer.ShiftClamps() == 0 && !frame.sessionFallbackRequested;
	}
	pass = pass && hotrodTrace;
	printf("deployed registry: %u profiles %u rejected, %d engine nodes %d exhaust nodes, "
		"%d start %d shutdown, %d unknown keys, hotrod handoffs %d/%d -> %s\n",
		(unsigned)result.profiles.size(), (unsigned)result.rejected.size(), engineNodes, exhaustNodes,
		withStart, withShutdown, result.unknownKeys, firstSwaps, secondSwaps, pass ? "PASS" : "FAIL");
	return pass;
}

static bool NoShutdownTeardownGate()
{
	Profile profile;
	ParseOne(MinimalProfileText(), profile);
	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Mixer mixer;
	mixer.Begin(&profile, false);
	Frame frame;
	for (int step = 0; step < 30; step++) {
		mixer.Update(Steady(1500.0f), frame);
		router.Apply(frame);
	}
	mixer.RequestStop();
	bool finished = false;
	int steps = 0;
	for (; steps < 200 && !finished; steps++) {
		mixer.Update(Steady(1500.0f), frame);
		router.Apply(frame);
		if (frame.sessionFinished) finished = true;
	}
	float seconds = steps / 60.0f;
	bool pass = finished && router.ActiveVoices() == 0 && seconds < 1.0f;
	printf("teardown without shutdown asset: finished %s after %.2fs, voices %d -> %s\n",
		finished ? "ok" : "bad", seconds, router.ActiveVoices(), pass ? "PASS" : "FAIL");
	return pass;
}

static bool PostLoadFadeGate()
{
	PostLoadFade fade;
	fade.Begin(false);
	fade.Update(9000);
	bool pass = fade.gain == 1.0f;
	fade.Begin(true);
	fade.Update(9000);
	pass = pass && fade.gain == 0;
	fade.Update(10000);
	pass = pass && fade.gain > 0 && fade.gain < 0.02f;
	float beforePause = fade.gain;
	fade.Pause();
	fade.Update(60000);
	pass = pass && fade.gain == beforePause;
	fade.Update(60016);
	pass = pass && fade.gain > beforePause && fade.gain < 0.03f;
	fade.Begin(true);
	fade.Update(UINT32_MAX - 7);
	fade.Update(8);
	pass = pass && fade.elapsed == 16 && fade.gain > 0;

	FakeDevice fake;
	VoiceRouter router;
	router.Configure(MakeDevice(fake));
	Frame frame;
	frame.voices[0].active = true;
	frame.voices[0].path = "engine.wav";
	frame.voices[0].gain = 0.8f;
	frame.voices[0].speed = 1.1f;
	frame.transients[kTransient_Aux].valid = true;
	frame.transients[kTransient_Aux].path = "cue.wav";
	frame.transients[kTransient_Aux].gain = 0.6f;
	fade.Begin(true);
	fade.Update(0);
	router.Apply(frame, fade.gain);
	pass = pass && fake.gain[0] == 0 && fake.playing[0]
		&& Near(fake.gain[kMaxVoices + kTransient_Aux], 0.6f, 0.0001f);
	frame.transients[kTransient_Aux].valid = false;
	float previous = 0;
	for (unsigned now = 16; now <= 512; now += 16) {
		fade.Update(now);
		router.Apply(frame, fade.gain);
		pass = pass && fake.gain[0] >= previous
			&& fake.gain[0] - previous < 0.05f && fake.gain[0] <= 0.8f;
		previous = fake.gain[0];
	}
	pass = pass && fade.gain == 1.0f && fake.gain[0] == 0.8f
		&& fake.AcquireCount("engine.wav") == 1 && fake.plays == 2
		&& fake.speedCalls[0] == 1 && fake.gainCalls[0] > 10;
	int calls = fake.gainCalls[0];
	router.Apply(frame, fade.gain);
	pass = pass && calls == fake.gainCalls[0];
	router.Apply(frame, 0);
	pass = pass && fake.gain[0] == 0 && fake.playing[0];
	frame.voices[0].active = false;
	router.Apply(frame, 0);
	pass = pass && !fake.playing[0] && fake.stops == 1;
	fade.Begin(false);
	frame.voices[0].active = true;
	router.Apply(frame, fade.gain);
	pass = pass && fake.gain[0] == 0.8f;
	printf("post-load fade: first-update mute, stalled/paused clock, wrap, constant-gain routing, endpoint, teardown and normal entry -> %s\n",
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool AsyncLoadHandoffGate()
{
	struct AsyncDevice {
		float time = 0;
		float delay = 0.12f;
		std::string live[kDeviceSlots];
		float playAt[kDeviceSlots] = {};
		float gain[kDeviceSlots] = {};
		float speed[kDeviceSlots] = {};
		int speedCallsBeforePlay[kDeviceSlots] = {};
		int speedCallsAfterPlay[kDeviceSlots] = {};
		int prematureAudible = 0;
		int audibleStops = 0;
		int stops = 0;
		bool queued[kDeviceSlots] = {};

		bool Ready(int slot) const { return queued[slot] && time >= playAt[slot]; }
	};
	AsyncDevice async;
	AudioDevice dev;
	dev.context = &async;
	dev.acquire = [](void* ctx, int slot, const char* path, bool) -> bool {
		auto& d = *(AsyncDevice*)ctx;
		d.live[slot] = path ? path : "";
		d.queued[slot] = false;
		d.gain[slot] = 0;
		d.speed[slot] = 0;
		d.speedCallsBeforePlay[slot] = 0;
		d.speedCallsAfterPlay[slot] = 0;
		return true;
	};
	dev.play = [](void* ctx, int slot) {
		auto& d = *(AsyncDevice*)ctx;
		d.queued[slot] = true;
		d.playAt[slot] = d.time + d.delay;
	};
	dev.stop = [](void* ctx, int slot) {
		auto& d = *(AsyncDevice*)ctx;
		d.stops++;
		if (d.Ready(slot) && d.gain[slot] > kMuteThreshold) d.audibleStops++;
		d.live[slot].clear();
		d.queued[slot] = false;
		d.gain[slot] = 0;
	};
	dev.setGain = [](void* ctx, int slot, float value) {
		auto& d = *(AsyncDevice*)ctx;
		if (value > kAudibleCutGain && !d.Ready(slot)) d.prematureAudible++;
		d.gain[slot] = value;
	};
	dev.setSpeed = [](void* ctx, int slot, float value) {
		auto& d = *(AsyncDevice*)ctx;
		d.speed[slot] = value;
		if (d.Ready(slot)) d.speedCallsAfterPlay[slot]++;
		else d.speedCallsBeforePlay[slot]++;
	};
	dev.isPlaying = [](void* ctx, int slot) -> bool {
		return ((AsyncDevice*)ctx)->Ready(slot);
	};
	dev.move = [](void* ctx, int from, int to) {
		auto& d = *(AsyncDevice*)ctx;
		d.live[to] = d.live[from];
		d.playAt[to] = d.playAt[from];
		d.gain[to] = d.gain[from];
		d.speed[to] = d.speed[from];
		d.queued[to] = d.queued[from];
		d.live[from].clear();
		d.queued[from] = false;
		d.gain[from] = 0;
	};

	Profile profile;
	if (!ParseOne(MinimalProfileText("sNodeBlend=switch\n"), profile))
		return false;
	Mixer mixer;
	VoiceRouter router;
	router.Configure(dev);
	mixer.Begin(&profile, false);
	const float dt = 1.0f / 60.0f;
	bool sawPlaying = false;
	int gapFrames = 0;
	bool sawResend = false;
	auto step = [&](float rpm) {
		async.time += dt;
		router.RefreshPlaying();
		Controls c = Steady(rpm, dt);
		c.playingMask = router.PlayingMask();
		c.gateByPlaying = true;
		Frame frame;
		mixer.Update(c, frame);
		router.Apply(frame, 1.0f, dt);
		int playingAudible = 0;
		for (int s = 0; s < kMaxVoices; s++) {
			if (async.Ready(s) && async.gain[s] > kAudibleCutGain) playingAudible++;
			if (async.speedCallsAfterPlay[s] > 0) sawResend = true;
		}
		if (playingAudible > 0) sawPlaying = true;
		else if (sawPlaying) gapFrames++;
	};
	//settle on node 0 (1000 RPM) past its 120ms load delay
	for (int i = 0; i < 20; i++) step(1000.0f);
	//jump to 2500 RPM (> 2.0x pitchMax of node 0) so node 1 (b.wav) starts a 120ms async load
	for (int i = 0; i < 30; i++) step(2500.0f);
	bool onNode1 = false;
	for (int s = 0; s < kMaxVoices; s++)
		if (async.Ready(s) && async.live[s] == "Data\\Sound\\fx\\b.wav" && async.gain[s] > 0.5f)
			onNode1 = true;
	bool pass = sawPlaying && gapFrames == 0 && async.prematureAudible == 0
		&& async.audibleStops == 0 && sawResend && onNode1;
	printf("async load handoff: gaps %d premature %d resend %s on-target %s -> %s\n",
		gapFrames, async.prematureAudible, sawResend ? "yes" : "no",
		onNode1 ? "yes" : "no", pass ? "PASS" : "FAIL");
	return pass;
}

static bool HighFpsDrainGate()
{
	struct TimedDevice {
		float time = 0;
		float lastAudible[kDeviceSlots] = {};
		bool wasAudible[kDeviceSlots] = {};
		float gain[kDeviceSlots] = {};
		bool playing[kDeviceSlots] = {};
		float minStopDelay = 999.0f;
		int stops = 0;
	};
	TimedDevice timed;
	AudioDevice dev;
	dev.context = &timed;
	dev.acquire = [](void* ctx, int slot, const char*, bool) -> bool {
		auto& d = *(TimedDevice*)ctx;
		d.gain[slot] = 0;
		d.playing[slot] = false;
		d.wasAudible[slot] = false;
		return true;
	};
	dev.play = [](void* ctx, int slot) {
		((TimedDevice*)ctx)->playing[slot] = true;
	};
	dev.stop = [](void* ctx, int slot) {
		auto& d = *(TimedDevice*)ctx;
		d.stops++;
		if (d.wasAudible[slot]) {
			float delay = d.time - d.lastAudible[slot];
			if (delay < d.minStopDelay) d.minStopDelay = delay;
		}
		d.playing[slot] = false;
		d.wasAudible[slot] = false;
	};
	dev.setGain = [](void* ctx, int slot, float value) {
		auto& d = *(TimedDevice*)ctx;
		d.gain[slot] = value;
		if (value > kMuteThreshold) {
			d.wasAudible[slot] = true;
			d.lastAudible[slot] = d.time;
		}
	};
	dev.setSpeed = [](void*, int, float) {
	};
	dev.isPlaying = [](void* ctx, int slot) -> bool {
		return ((TimedDevice*)ctx)->playing[slot];
	};
	dev.move = [](void* ctx, int from, int to) {
		auto& d = *(TimedDevice*)ctx;
		d.lastAudible[to] = d.lastAudible[from];
		d.wasAudible[to] = d.wasAudible[from];
		d.gain[to] = d.gain[from];
		d.playing[to] = d.playing[from];
		d.wasAudible[from] = false;
		d.gain[from] = 0;
		d.playing[from] = false;
	};

	bool pass = true;
	//the player backend settles once from the frame tick and applies without settling
	for (bool frameTick : {false, true}) {
		timed = TimedDevice();
		VoiceRouter router;
		router.Configure(dev);
		const float dt = 1.0f / 144.0f;
		auto step = [&](const Frame& frame) {
			timed.time += dt;
			if (frameTick) router.SettleDrains(dt);
			router.Apply(frame, 1.0f, dt, !frameTick);
		};
		Frame frame;
		frame.voices[0].active = true;
		frame.voices[0].path = "loop.wav";
		frame.voices[0].gain = 0.6f;
		step(frame);
		//fade to zero on frame N, deactivate on frame N+1 (7ms later at 144 FPS)
		frame.voices[0].gain = 0;
		step(frame);
		frame.voices[0] = Voice();
		step(frame);
		bool heldInDrain = timed.stops == 0 && router.PendingDrains() == 1;
		for (int i = 0; i < 20 && router.PendingDrains() > 0; i++) step(frame);
		bool ok = heldInDrain && timed.stops == 1 && router.PendingDrains() == 0
			&& timed.minStopDelay >= kDrainSeconds - 0.001f && timed.minStopDelay < kDrainSeconds + 3 * dt;
		printf("high-fps drain (%s): held %s stops %d min-delay %.1fms -> %s\n", frameTick ? "frame tick" : "apply",
			heldInDrain ? "yes" : "no", timed.stops, timed.minStopDelay * 1000.0f, ok ? "PASS" : "FAIL");
		pass = pass && ok;
	}
	return pass;
}

int main(int argc, char** argv)
{
	if (argc > 1) g_goldenDir = argv[1];
	if (argc > 2) g_registry = argv[2];
	bool pass = true;
	if (!ProfileParsingGate()) pass = false;
	if (!RuntimePathGate()) pass = false;
	if (!GoldenCorpusGate()) pass = false;
	if (!NodeSelectionGate()) pass = false;
	if (!CurveGate()) pass = false;
	if (!CrossfadeWidthGate()) pass = false;
	if (!SwitchModeGate()) pass = false;
	if (!SwapContinuityGate()) pass = false;
	if (!ShiftOverlapGate()) pass = false;
	if (!ShiftLockGate()) pass = false;
	if (!ShiftGlideGate()) pass = false;
	if (!GearRiseGate()) pass = false;
	if (!ShiftTraverseGate()) pass = false;
	if (!ClutchDipGate()) pass = false;
	if (!PerNodePitchGate()) pass = false;
	if (!HysteresisGate()) pass = false;
	if (!SlotTransitionGate()) pass = false;
	if (!EntryRampGate()) pass = false;
	if (!SourceRpmMapGate()) pass = false;
	if (!DuplicateNodeGate()) pass = false;
	if (!InactiveHoldGate()) pass = false;
	if (!LoadGate()) pass = false;
	if (!MissingOffLoadGate()) pass = false;
	if (!ShiftGate()) pass = false;
	if (!ReversalTieGate()) pass = false;
	if (!StartupGate()) pass = false;
	if (!IdleBoostGate()) pass = false;
	if (!CrankingGate()) pass = false;
	if (!DeadbandGate()) pass = false;
	if (!AcquireFailureGate()) pass = false;
	if (!PauseGate()) pass = false;
	if (!TeardownGate()) pass = false;
	if (!DismountAudioGate()) pass = false;
	if (!NoShutdownTeardownGate()) pass = false;
	if (!PostLoadFadeGate()) pass = false;
	if (!CutGate()) pass = false;
	if (!VoiceCapGate()) pass = false;
	if (!ControlRejectionGate()) pass = false;
	if (!AsyncLoadHandoffGate()) pass = false;
	if (!HighFpsDrainGate()) pass = false;
	if (!g_registry.empty() && !DeployedRegistryGate()) pass = false;
	printf("vehicle audio harness: %s\n", pass ? "PASS" : "FAIL");
	return pass ? 0 : 1;
}
