#include "../drivables/OneBodyPolicy.h"
#include "../dynamics/ParkedTyre.h"

#include <cstdio>
#include <initializer_list>

using namespace Drivables::OneBodyPolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	ParkedBodyContract valid;
	valid.keyframed = true;
	valid.activationLayer = true;
	valid.collisionEnabled = true;
	valid.ungrouped = true;
	valid.friction = kParkedFriction;
	const void* firstBody = (const void*)1;
	const void* replacementBody = (const void*)2;
	Check(AuditBody(false, false, false, true, true, firstBody, firstBody, valid)
		== kBodyAuditKeep, "configured parked body stays armed");
	Check(AuditBody(false, false, false, false, false, firstBody, nullptr)
		== kBodyAuditClear, "stream-out forgets the dead body address");
	Check(AuditBody(false, false, false, true, true, firstBody, replacementBody, valid)
		== kBodyAuditQueue, "streamed replacement body is reconfigured");
	ParkedBodyContract reset = valid;
	reset.keyframed = false;
	Check(AuditBody(false, false, false, true, true, firstBody, firstBody, reset)
		== kBodyAuditQueue, "in-place dynamic reset is reconfigured");
	reset = valid;
	reset.activationLayer = false;
	Check(AuditBody(false, false, false, true, true, firstBody, firstBody, reset)
		== kBodyAuditQueue, "lost activation layer is reconfigured");
	reset = valid;
	reset.collisionEnabled = false;
	Check(AuditBody(false, false, false, true, true, firstBody, firstBody, reset)
		== kBodyAuditQueue, "disabled parked collision is reconfigured");
	reset = valid;
	reset.ungrouped = false;
	Check(AuditBody(false, false, false, true, true, firstBody, firstBody, reset)
		== kBodyAuditQueue, "stale collision group is reconfigured");
	reset = valid;
	reset.friction = 0;
	Check(AuditBody(false, false, false, true, true, firstBody, firstBody, reset)
		== kBodyAuditQueue, "lost parked friction is reconfigured");
	Check(AuditBody(true, false, false, true, true, firstBody, replacementBody, valid)
		== kBodyAuditIgnored, "driving body is not parked by the audit");
	Check(AuditBody(false, true, false, true, true, firstBody, replacementBody, valid)
		== kBodyAuditIgnored, "coasting body is not parked by the audit");
	Check(AuditBody(false, false, true, true, true, firstBody, replacementBody, valid)
		== kBodyAuditIgnored, "bumped body stays under settle ownership");
	Check(MotionOwnsBody(true, false, false)
		&& MotionOwnsBody(false, true, false)
		&& MotionOwnsBody(false, false, true)
		&& !MotionOwnsBody(false, false, false),
		"every live-physics owner blocks parked reconciliation");

	int queued = 0;
	for (unsigned long hull = 1; hull <= 16; hull++) {
		const void* oldBody = reinterpret_cast<const void*>(
			static_cast<std::uintptr_t>(hull * 2));
		const void* newBody = reinterpret_cast<const void*>(
			static_cast<std::uintptr_t>(hull * 2 + 1));
		if (AuditBody(false, false, false, true, true, oldBody, newBody, valid)
			== kBodyAuditQueue)
			queued++;
	}
	Check(queued == 16, "sixteen streamed hulls rearm independently");

	Check(DeferActivation(true) && !DeferActivation(false) && !DeferActivation(true, true),
		"activation waits for pending body configuration unless the hull is coasting");
	Check(!ConsumePendingActivation(0x101, 0x102),
		"configuring another car cannot consume the pending activation");
	Check(ConsumePendingActivation(0x101, 0x101),
		"the requested car activates when its body is ready");

	float datumGround[5] = { 4347.0f, 4346.5f, 4347.4f, 4347.2f, 4346.8f };
	float datumNormal[5] = { 1, 0.98f, 0.96f, 0.99f, 0.97f };
	bool datumHit[5] = { true, true, true, true, true };
	DatumConsensus datum = ResolveDatumConsensus(
		datumGround, datumNormal, datumHit, 5, 12.0f, 0.55f, 4);
	Check(datum.accepted && datum.hits == 5 && datum.agreeing == 5
		&& datum.spread < 1.0f, "flat multi-ray datum accepts a large recovery");
	datumGround[0] = 4375.0f;
	datumGround[1] = 4374.0f;
	datumGround[2] = 4347.0f;
	datumGround[3] = 4346.5f;
	datumGround[4] = 4347.5f;
	datum = ResolveDatumConsensus(
		datumGround, datumNormal, datumHit, 5, 8.0f, 0.55f, 4);
	Check(!datum.accepted && datum.agreeing == 3,
		"split roof and terrain heights reject an unsafe datum");
	datumGround[0] = datumGround[1] = datumGround[2] = datumGround[3] = datumGround[4] = 4347.0f;
	datumNormal[2] = -1.0f;
	datum = ResolveDatumConsensus(
		datumGround, datumNormal, datumHit, 5, 12.0f, 0.55f, 4);
	Check(datum.accepted && datum.hits == 4,
		"one downward-facing hit cannot veto four floor hits");
	Check(DatumPending(kParkedDatumMiss) && DatumPending(kParkedDatumUnsafe)
		&& !DatumPending(kParkedDatumAccepted),
		"misses and unsafe readings remain pending");
	DatumRetryState retry = NextDatumRetry(kParkedDatumMiss, 0);
	Check(retry.pending && retry.failures == 1 && retry.wait == 0.5f,
		"first datum miss receives a short retry delay");
	retry = NextDatumRetry(kParkedDatumUnsafe, retry.failures);
	Check(retry.pending && retry.failures == 2 && retry.wait == 1.0f,
		"repeated unsafe datum doubles its retry delay");
	retry = NextDatumRetry(kParkedDatumMiss, 4);
	Check(retry.pending && retry.failures == 5 && retry.wait == 8.0f,
		"persistent datum failure reaches the retry ceiling");
	retry = NextDatumRetry(kParkedDatumMiss, retry.failures);
	Check(retry.pending && retry.failures == 6 && retry.wait == 8.0f,
		"persistent datum failure stays at the retry ceiling");
	retry = NextDatumRetry(kParkedDatumAccepted, retry.failures);
	Check(!retry.pending && retry.failures == 0 && retry.wait == 0,
		"accepted datum clears retry state");
	Check(LargeDatumCorroborated(25.5f, false, 0, 4347.0f, 64.0f, 12.0f)
		&& LargeDatumCorroborated(282.6f, true, 4347.5f, 4347.0f, 64.0f, 12.0f),
		"ordinary lift and terrain-backed deep recovery are accepted");
	Check(!LargeDatumCorroborated(282.6f, false, 0, 4347.0f, 64.0f, 12.0f)
		&& !LargeDatumCorroborated(282.6f, true, 4400.0f, 4347.0f, 64.0f, 12.0f),
		"deep recovery rejects an uncorroborated overhang");
	Check(DatumDropSafe(-12.0f, 12.0f) && DatumDropSafe(25.5f, 12.0f),
		"datum accepts a bounded drop and every upward recovery");
	Check(!DatumDropSafe(-12.01f, 12.0f)
		&& !DatumDropSafe((std::numeric_limits<float>::infinity)(), 12.0f)
		&& !DatumDropSafe(0, -1.0f),
		"datum rejects a large drop and invalid limits");
	Check(ResolveBumpedSettle(1.2f, 2.0f, 0.001f, 0.001f)
		&& !ResolveBumpedSettle(1.0f, 2.0f, 0.001f, 0.001f),
		"a still bumped hull settles after its rest window");
	Check(!ResolveBumpedSettle(0, 11.9f, 0.1f, 0.1f)
		&& ResolveBumpedSettle(0, 12.0f, 0.1f, 0.1f)
		&& !ResolveBumpedSettle(0, 12.0f, 0.3f, 0.1f),
		"a nudged slow drifter reparks at the age timeout");
	Check(ResolveBumpedSettle(0, 30.0f, 5.0f, 5.0f)
		&& !ResolveBumpedSettle(0, 29.9f, 5.0f, 5.0f),
		"the hard cap reparks a hull that never rests");
	Check(!ResolveBumpedSettle(std::numeric_limits<float>::quiet_NaN(), 40.0f,
			0.001f, 0.001f)
		&& !ResolveBumpedSettle(1.5f, 2.0f,
			std::numeric_limits<float>::quiet_NaN(), 0.001f),
		"bumped settle fails closed on invalid inputs");

	Check(ParkedTyre::Rest(.49f,.02f,.05f,.01f,true) == ParkedTyre::kRestSeconds
		&& ParkedTyre::Rest(.49f,.02f,.05f,.01f,false) == 0
		&& ParkedTyre::Rest(.49f,.02f,.15f,.01f,true) == 0
		&& ParkedTyre::Rest(.49f,.02f,.05f,.1f,true) == 0,
		"road hulls require a supported low-speed window, not an age timeout");
	Check(ParkedTyre::Impulse(-10, .01f, 1000, 100, .02f, 10, 1) == 40,
		"tyre resistance caps at the target deceleration");
	Check(ParkedTyre::Impulse(-.1f, .01f, 1000, 100, .02f, 10, 1) == 10,
		"native point effective mass prevents reversing a slow contact");
	Check(ParkedTyre::Impulse(-10, .01f, 10, 100, .02f, 10, .5f) == 5,
		"tyre resistance cannot exceed the contact load times grip");
	Check(ParkedTyre::Impulse(-10, .01f, 0, 100, .02f, 10, 1) == 0
		&& ParkedTyre::Impulse(-10, .01f, 1000, 100, .02f, 10, 0) == 0
		&& ParkedTyre::Impulse(0, .01f, 1000, 100, .02f, 10, 1) == 0
		&& ParkedTyre::Impulse(10, .01f, 1000, 100, .02f, 10, 1) == 0,
		"unsupported, gripless and non-closing contacts receive no impulse");
	for (float invalid : {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(),
		(std::numeric_limits<float>::infinity)()}) {
		Check(ParkedTyre::Impulse(-10, invalid, 1000, 100, .02f, 10, 1) == 0
			&& ParkedTyre::Impulse(-10, .01f, 1000, invalid, .02f, 10, 1) == 0
			&& ParkedTyre::Impulse(-10, .01f, 1000, 100, invalid, 10, 1) == 0
			&& ParkedTyre::Impulse(-10, .01f, 1000, 100, .02f, invalid, 1) == 0,
			"invalid mass, timestep and unit conversions fail closed");
	}
	Check(ParkedTyre::Impulse(-10, .01f, 1000, 100, .11f, 10, 1) == 0
		&& ParkedTyre::Rest(.49f, .11f, 0, 0, true) == 0,
		"a stalled frame neither kicks nor instantly freezes the hull");
	Check(ResolveBumpedAction(true, false, 1.5f, 2.0f, 0, 0) == kBumpedRelease,
		"an occupied stationary hull releases the bump watcher instead of parking");
	Check(ResolveBumpedAction(true, false, 0, 30.0f, 5, 5) == kBumpedRelease,
		"boarding a bumped aircraft defeats the thirty second repark timeout");
	Check(ResolveBumpedAction(false, true, 0, 30.0f, 5, 5) == kBumpedRelease,
		"an unoccupied coast keeps physics ownership beyond the bump timeout");
	Check(ResolveBumpedAction(false, false, 0, 2.0f, 5, 5) == kBumpedWatch
		&& ResolveBumpedAction(false, false, 1.5f, 2.0f, 0, 0) == kBumpedPark,
		"unclaimed bumped hulls still settle normally");
	Check(ResolveBumpedAction(false, false, 0, 30.0f, 5, 5) == kBumpedPark,
		"unclaimed bumped hulls retain their hard timeout");

	Check(NextDatumRetry(kParkedDatumUnsupported, 7).failures == 7
		&& NextDatumRetry(kParkedDatumUnchanged, 7).wait == 8,
		"unchanged unsupported terrain is watched without counting new failed solves");
	for (unsigned failures : {0u, 7u, 100u}) {
		auto unloaded = NextDatumRetry(kParkedDatumUnloaded, failures);
		Check(unloaded.pending && unloaded.failures == failures && unloaded.wait == 8,
			"streamed-out bodies retain pending work without counting a failed solve");
	}
	std::printf("one-body policy %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}
