#include "nvse/GameObjects.h"
#include "WheelGuardDiagnostics.h"
#include "SceneApi.h"
#include "Log.h"
#include "../dynamics/HavokBody.h"
#include <algorithm>
#include <cstring>

namespace Drivables::WheelGuardDiagnostics
{
	static WheelGuardTrace s_dbgWheelGuard[6];
	constexpr UInt32 kWheelGuardPerfSamples = 256;
	struct WheelGuardPerf
	{
		UInt32 refID = 0, baseID = 0;
		float elapsed = 0;
		UInt32 frames = 0, stored = 0, dropped = 0;
		GroundQueryStats queries;
		double totalMicros = 0;
		float maxMicros = 0;
		float micros[kWheelGuardPerfSamples] = {};
		int wheelCount = 0;
		WheelGuardTrace worstPre[6];
		WheelGuardTrace worstPost[6];
	};
	static WheelGuardPerf s_wheelGuardPerf;
	static double s_wheelGuardQpcToMicros = 0;


	const char* SampleName(int sample)
	{
		switch (sample) {
			case kWheelSampleCentre: return "centre";
			case kWheelSampleLongitudinal: return "long";
			case kWheelSampleLeft: return "left";
			case kWheelSampleRight: return "right";
			default: return "none";
		}
	}

	static UInt32 GroundCounterDelta(UInt32 after, UInt32 before)
	{
		return after >= before ? after - before : after;
	}

	void Begin(UInt32 refID, UInt32 baseID,
		GroundQueryStats& before, LARGE_INTEGER& start)
	{
#if DRIVABLES_BUILD_MODE != 0
		before = {};
		start = {};
		return;
#endif
		if (s_wheelGuardPerf.refID != refID || s_wheelGuardPerf.baseID != baseID) {
			s_wheelGuardPerf = WheelGuardPerf();
			s_wheelGuardPerf.refID = refID;
			s_wheelGuardPerf.baseID = baseID;
		}
		if (s_wheelGuardQpcToMicros <= 0) {
			LARGE_INTEGER frequency;
			QueryPerformanceFrequency(&frequency);
			s_wheelGuardQpcToMicros = frequency.QuadPart
				? 1000000.0 / (double)frequency.QuadPart : 0;
		}
		before = SceneQueries::Stats();
		QueryPerformanceCounter(&start);
	}

	static void BankWheelGuardPerf(const WheelGuardTrace* trace, int count)
	{
		if (!trace) return;
		if (count < 0) count = 0;
		else if (count > 6) count = 6;
		s_wheelGuardPerf.wheelCount = count;
		for (int w = 0; w < count; w++) {
			if (!trace[w].valid) continue;
			if (!s_wheelGuardPerf.worstPre[w].valid
				|| trace[w].pre < s_wheelGuardPerf.worstPre[w].pre)
				s_wheelGuardPerf.worstPre[w] = trace[w];
			if (!s_wheelGuardPerf.worstPost[w].valid
				|| trace[w].post < s_wheelGuardPerf.worstPost[w].post)
				s_wheelGuardPerf.worstPost[w] = trace[w];
		}
	}

	static void ResetWheelGuardPerfWindow()
	{
		UInt32 refID = s_wheelGuardPerf.refID;
		UInt32 baseID = s_wheelGuardPerf.baseID;
		s_wheelGuardPerf = WheelGuardPerf();
		s_wheelGuardPerf.refID = refID;
		s_wheelGuardPerf.baseID = baseID;
	}

	static bool EndWheelGuardPerf(float dt, const GroundQueryStats& before,
		const LARGE_INTEGER& start)
	{
		LARGE_INTEGER end;
		QueryPerformanceCounter(&end);
		WheelGuardPerf& perf = s_wheelGuardPerf;
		float micros = (float)((double)(end.QuadPart - start.QuadPart)
			* s_wheelGuardQpcToMicros);
		if (!HavokBody::Finite(micros) || micros < 0) micros = 0;
		perf.elapsed += dt;
		perf.frames++;
		perf.totalMicros += micros;
		if (micros > perf.maxMicros) perf.maxMicros = micros;
		if (perf.stored < kWheelGuardPerfSamples) perf.micros[perf.stored++] = micros;
		else perf.dropped++;
		perf.queries.rays += GroundCounterDelta(SceneQueries::Stats().rays, before.rays);
		perf.queries.hits += GroundCounterDelta(SceneQueries::Stats().hits, before.hits);
		perf.queries.accepted += GroundCounterDelta(
			SceneQueries::Stats().accepted, before.accepted);
		perf.queries.selfRejected += GroundCounterDelta(
			SceneQueries::Stats().selfRejected, before.selfRejected);
		perf.queries.actorRejected += GroundCounterDelta(
			SceneQueries::Stats().actorRejected, before.actorRejected);
		perf.queries.foreignVehicleRejected += GroundCounterDelta(
			SceneQueries::Stats().foreignVehicleRejected, before.foreignVehicleRejected);
		perf.queries.aboveAxleRejected += GroundCounterDelta(
			SceneQueries::Stats().aboveAxleRejected, before.aboveAxleRejected);
		perf.queries.invalid += GroundCounterDelta(
			SceneQueries::Stats().invalid, before.invalid);
		perf.queries.budget += GroundCounterDelta(
			SceneQueries::Stats().budget, before.budget);
		perf.queries.busy += GroundCounterDelta(SceneQueries::Stats().busy, before.busy);
		if (perf.elapsed < 1.0f) return false;

		float ordered[kWheelGuardPerfSamples];
		if (perf.stored) memcpy(ordered, perf.micros, perf.stored * sizeof(float));
		std::sort(ordered, ordered + perf.stored);
		UInt32 p95Index = perf.stored ? (perf.stored - 1) * 95 / 100 : 0;
		UInt32 p99Index = perf.stored ? (perf.stored - 1) * 99 / 100 : 0;
		float mean = perf.frames ? (float)(perf.totalMicros / perf.frames) : 0;
		float p95 = perf.stored ? ordered[p95Index] : 0;
		float p99 = perf.stored ? ordered[p99Index] : 0;
		Log("wheelguardperf: session P ref %08X base %08X sec %.2f frames %u samples %u/%u rays %u hits %u accepted %u reject self/actor/vehicle/above/invalid %u/%u/%u/%u/%u fail %u/%u us %.1f/%.1f/%.1f/%.1f",
			perf.refID, perf.baseID, perf.elapsed, perf.frames, perf.stored, perf.dropped,
			perf.queries.rays, perf.queries.hits, perf.queries.accepted,
			perf.queries.selfRejected, perf.queries.actorRejected,
			perf.queries.foreignVehicleRejected, perf.queries.aboveAxleRejected,
			perf.queries.invalid,
			perf.queries.budget, perf.queries.busy,
			mean, p95, p99, perf.maxMicros);
		return true;
	}

	void LogProbe(const char* tag, const char* phase,
		UInt32 refID, UInt32 baseID, int wheel, UInt32 frame, UInt32 substeps,
		const WheelClearanceProbe& probe)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		const GroundContactTrace& ground = probe.ground;
		float reconstructed = probe.supportZ - probe.groundZ - probe.safety;
		Log("%s: session P frame %u substeps %u query %u/%u ref %08X base %08X %s phase %s sample %s probe/hit/derived %u/%u/%u centre %.2f/%.2f/%.2f support %.2f/%.2f/%.2f ray %.2f/%.2f/%.2f..%.2f fraction %.6f hit %.2f/%.2f/%.2f clr/calc/safe %.3f/%.3f/%.2f normal %.3f/%.3f/%.3f owner %08X/%08X body/col %p/%p filter %08X/%08X layer %u mat %d keys %08X/%08X/%08X/%08X/%08X/%08X/%08X/%08X cand %u reject self/actor/vehicle/above/invalid %u/%u/%u/%u/%u fail %u/%u",
			tag, frame, substeps, ground.frame, ground.serial, refID, baseID,
			kWheelNames6[wheel], phase, SampleName(probe.sample),
			probe.valid ? 1 : 0, ground.valid ? 1 : 0, probe.derived ? 1 : 0,
			probe.centerX, probe.centerY, probe.centerZ,
			probe.supportX, probe.supportY, probe.supportZ,
			ground.rayX, ground.rayY, ground.rayFromZ, ground.rayToZ, ground.fraction,
			ground.rayX, ground.rayY, ground.hitZ,
			probe.clearance, reconstructed, probe.safety,
			ground.normal.x, ground.normal.y, ground.normal.z,
			ground.ownerRefID, ground.ownerBaseID, ground.body, ground.collidable,
			ground.queryFilterInfo, ground.hitFilterInfo, ground.layer, ground.material,
			(UInt32)ground.shapeKeys[0], (UInt32)ground.shapeKeys[1],
			(UInt32)ground.shapeKeys[2], (UInt32)ground.shapeKeys[3],
			(UInt32)ground.shapeKeys[4], (UInt32)ground.shapeKeys[5],
			(UInt32)ground.shapeKeys[6], (UInt32)ground.shapeKeys[7],
			ground.candidates, ground.selfRejected, ground.actorRejected,
			ground.foreignVehicleRejected, ground.aboveAxleRejected,
			ground.invalid, ground.budget, ground.busy);
	}

	void ResetFrame()
	{
		for (int w = 0; w < 6; w++) s_dbgWheelGuard[w] = WheelGuardTrace();
	}

	WheelGuardTrace& Sample(int wheel) { return s_dbgWheelGuard[wheel]; }

	void EndFrame(float dt, const GroundQueryStats& wheelGuardQueriesBefore,
		const LARGE_INTEGER& wheelGuardStart, int wheelCount)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		BankWheelGuardPerf(s_dbgWheelGuard, wheelCount);
		if (EndWheelGuardPerf(dt, wheelGuardQueriesBefore, wheelGuardStart)) {
			WheelGuardPerf& perf = s_wheelGuardPerf;
			int worstPre = -1, worstPost = -1;
			for (int w = 0; w < perf.wheelCount; w++) {
				if (perf.worstPre[w].valid
					&& (worstPre < 0
						|| perf.worstPre[w].pre < perf.worstPre[worstPre].pre))
					worstPre = w;
				if (perf.worstPost[w].valid
					&& (worstPost < 0
						|| perf.worstPost[w].post < perf.worstPost[worstPost].post))
					worstPost = w;
			}
			const WheelGuardTrace* reportTrace[2] = {};
			const char* reportBasis[2] = {};
			int reportWheel[2] = {};
			int reports = 0;
			int first = perf.worstPre[0].valid ? 0 : worstPre;
			if (first >= 0) {
				reportTrace[reports] = &perf.worstPre[first];
				reportBasis[reports] = first == 0 ? "fl-pre" : "worst-pre";
				reportWheel[reports++] = first;
			}
			if (worstPost >= 0
				&& (!reports || reportWheel[0] != worstPost
					|| reportTrace[0]->frame != perf.worstPost[worstPost].frame)) {
				reportTrace[reports] = &perf.worstPost[worstPost];
				reportBasis[reports] = "worst-post";
				reportWheel[reports++] = worstPost;
			}
			for (int i = 0; i < reports; i++) {
				int w = reportWheel[i];
				const WheelGuardTrace& trace = *reportTrace[i];
				Log("wheelguardsample: session P basis %s frame %u substeps %u ref %08X base %08X %s pre %.3f local raw/applied/ground/presentation/cap %.3f/%.3f/%.3f/%.3f/%.3f world ground/presentation %.3f/%.3f pcap %.2f rechecks %u post %.3f saturated %u support %.3f flight %u rollover %u rigDrop %.3f rail %.3f/%.3f node/parent %p/%p rest/local %.3f/%.3f radius/half/scale %.3f/%.3f/%.4f axisZ/localZworldZ %.4f/%.4f",
					reportBasis[i], trace.frame, trace.substeps,
					perf.refID, perf.baseID, kWheelNames6[w], trace.pre,
					trace.rawTravel, trace.appliedTravel, trace.groundTravel,
					trace.presentationTravel, trace.travelCap,
					trace.correction, trace.presentation, trace.presentationCap,
					trace.residualPasses, trace.post,
					trace.capSaturated ? 1 : 0, trace.support,
					trace.flight ? 1 : 0, trace.rollover ? 1 : 0,
					trace.rigDrop, trace.railBody, trace.railWheel,
					trace.node, trace.parent, trace.restZ, trace.localZ,
					trace.radius, trace.halfWidth, trace.scale, trace.axisZ,
					trace.localZWorldZ);
				LogProbe("wheelguardsample", "pre",
					perf.refID, perf.baseID, w, trace.frame,
					trace.substeps, trace.preProbe);
				LogProbe("wheelguardsample", "post",
					perf.refID, perf.baseID, w, trace.frame,
					trace.substeps, trace.postProbe);
			}
			ResetWheelGuardPerfWindow();
		}
	
	}

	void Summary(TESObjectREFR* veh, UInt32 refID, const Config& c, float lift,
		bool (*landscapeHeight)(TESObjectREFR*, float, float, float*))
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		Log("wheelguard: ref %08X base %08X pcap %.1f tcap %.1f/%.1f valid %u%u%u%u pre %.2f/%.2f/%.2f/%.2f post %.2f/%.2f/%.2f/%.2f fix %.2f+%.2f/%.2f+%.2f/%.2f+%.2f/%.2f+%.2f total %.2f/%.2f/%.2f/%.2f rechecks %u/%u/%u/%u sample %s/%s/%s/%s chassisLift %.3f",
			refID, veh->baseForm ? veh->baseForm->refID : 0,
			c.wheelPresentationCap, c.wheelTravelUpF, c.wheelTravelUpR,
			s_dbgWheelGuard[0].valid ? 1 : 0, s_dbgWheelGuard[1].valid ? 1 : 0,
			s_dbgWheelGuard[2].valid ? 1 : 0, s_dbgWheelGuard[3].valid ? 1 : 0,
			s_dbgWheelGuard[0].pre, s_dbgWheelGuard[1].pre,
			s_dbgWheelGuard[2].pre, s_dbgWheelGuard[3].pre,
			s_dbgWheelGuard[0].post, s_dbgWheelGuard[1].post,
			s_dbgWheelGuard[2].post, s_dbgWheelGuard[3].post,
			s_dbgWheelGuard[0].correction, s_dbgWheelGuard[0].presentation,
			s_dbgWheelGuard[1].correction, s_dbgWheelGuard[1].presentation,
			s_dbgWheelGuard[2].correction, s_dbgWheelGuard[2].presentation,
			s_dbgWheelGuard[3].correction, s_dbgWheelGuard[3].presentation,
			s_dbgWheelGuard[0].appliedTravel + s_dbgWheelGuard[0].groundTravel
				+ s_dbgWheelGuard[0].presentationTravel,
			s_dbgWheelGuard[1].appliedTravel + s_dbgWheelGuard[1].groundTravel
				+ s_dbgWheelGuard[1].presentationTravel,
			s_dbgWheelGuard[2].appliedTravel + s_dbgWheelGuard[2].groundTravel
				+ s_dbgWheelGuard[2].presentationTravel,
			s_dbgWheelGuard[3].appliedTravel + s_dbgWheelGuard[3].groundTravel
				+ s_dbgWheelGuard[3].presentationTravel,
			s_dbgWheelGuard[0].residualPasses, s_dbgWheelGuard[1].residualPasses,
			s_dbgWheelGuard[2].residualPasses, s_dbgWheelGuard[3].residualPasses,
			SampleName(s_dbgWheelGuard[0].postProbe.sample),
			SampleName(s_dbgWheelGuard[1].postProbe.sample),
			SampleName(s_dbgWheelGuard[2].postProbe.sample),
			SampleName(s_dbgWheelGuard[3].postProbe.sample), lift);
		WheelGuardTrace& fl = s_dbgWheelGuard[0];
		if (fl.valid) {
			WheelClearanceProbe& post = fl.postProbe;
			UInt32 baseID = veh->baseForm ? veh->baseForm->refID : 0;
			float landscapeZ = 0;
			bool landscape = landscapeHeight(veh, post.ground.rayX,
				post.ground.rayY, &landscapeZ);
			Log("wheelguardFL: frame %u substeps %u node %p parent %p rest/local %.3f/%.3f centre/support/gnd %.2f/%.2f/%.2f landscape %u/%.2f radius/half/scale %.3f/%.3f/%.4f axisZ %.4f localZworldZ %.4f rail %.3f/%.3f rigDrop %.3f rayXY %.1f/%.1f",
				fl.frame, fl.substeps,
				fl.node, fl.parent, fl.restZ, fl.localZ,
				post.centerZ, post.supportZ, post.groundZ,
				landscape ? 1 : 0, landscapeZ, fl.radius, fl.halfWidth,
				fl.scale, fl.axisZ, fl.localZWorldZ, fl.railBody,
				fl.railWheel, fl.rigDrop, post.ground.rayX, post.ground.rayY);
			Log("wheelguardchain: session P frame %u substeps %u ref %08X base %08X WheelFL pre %.3f local raw/applied/ground/presentation/cap %.3f/%.3f/%.3f/%.3f/%.3f world ground/presentation %.3f/%.3f pcap %.2f rechecks %u post %.3f saturated %u support %.3f flight %u rollover %u rigDrop %.3f rail %.3f/%.3f",
				fl.frame, fl.substeps, refID, baseID, fl.pre,
				fl.rawTravel, fl.appliedTravel, fl.groundTravel,
				fl.presentationTravel, fl.travelCap, fl.correction,
				fl.presentation, fl.presentationCap, fl.residualPasses, fl.post,
				fl.capSaturated ? 1 : 0, fl.support, fl.flight ? 1 : 0,
				fl.rollover ? 1 : 0, fl.rigDrop, fl.railBody, fl.railWheel);
			LogProbe("wheelguardprobe", "pre",
				refID, baseID, 0, fl.frame, fl.substeps, fl.preProbe);
			LogProbe("wheelguardprobe", "post",
				refID, baseID, 0, fl.frame, fl.substeps, fl.postProbe);
		}
	
	}
}
