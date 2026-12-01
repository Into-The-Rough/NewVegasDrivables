#include "internal/prefix.h"
#include "drivables/SupportDiagnostics.h"
#include "drivables/SceneQueries.h"
#include "drivables/Log.h"
#include <cstring>

namespace Drivables::SupportDiagnostics
{
	static bool Read()
	{
		char root[MAX_PATH] = {};
		DWORD length = GetModuleFileNameA(nullptr, root, sizeof(root));
		if (!length || length >= sizeof(root)) return false;
		if (char* slash = strrchr(root, '\\')) *slash = 0;
		char path[MAX_PATH + 40], user[MAX_PATH + 40];
		_snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables.ini", root);
		_snprintf_s(user, sizeof(user), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables_user.ini", root);
		bool enabled = GetPrivateProfileIntA("Advanced", "bSupportDiagnostics",
			GetPrivateProfileIntA("Advanced", "bSupportDiagnostics", 0, path), user) != 0;
		Log("support diagnostics: %s", enabled ? "contact, energy and impulse recorders on" : "off");
		return enabled;
	}

	bool Enabled()
	{
#if DRIVABLES_BUILD_MODE != 0
		return false;
#endif
		static const bool enabled = Read();
		return enabled;
	}

	void RecordRay(const SceneQueries::Context& context, const SceneQueries::RayRequest& request,
		const RaySample& sample)
	{
		static uint32_t next[4] = {}, vehicle = 0, previous = 0;
		static bool busy = false;
		if (!Enabled() || busy || sample.wheel >= 4) return;
		if (vehicle != sample.vehicle || context.frame < previous) {
			vehicle = sample.vehicle;
			for (auto& frame : next) frame = context.frame;
		}
		previous = context.frame;
		if (static_cast<int32_t>(context.frame - next[sample.wheel]) < 0) return;
		next[sample.wheel] = context.frame + 90;
		if (request.from.z <= request.to.z) return;
		busy = true;
		struct Guard {
			~Guard() { busy = false; }
		} guard;
		auto stats = SceneQueries::Stats();
		auto rejects = SceneQueries::RejectCount();
		SceneQueries::RayRequest vertical = request;
		vertical.to.x = vertical.from.x;
		vertical.to.y = vertical.from.y;
		float fraction = 1, height = 0;
		bool complete = false, support = false;
		NiVector3 normal;
		SceneQueries::RayOutputs output{&fraction};
		output.normal = &normal;
		output.complete = &complete;
		output.support = &support;
		bool hit = SceneQueries::ProbeRay(context, vertical, output);
		GroundProbePolicy policy;
		policy.above = 0;
		policy.below = request.from.z - request.to.z;
		GroundContactTrace trace;
		SceneQueries::GroundOutputs ground{&height};
		ground.trace = &trace;
		bool selected = SceneQueries::ProbeGroundSelected(context,
			{request.from, request.filterInfo, nullptr, nullptr, &policy}, ground);
		SceneQueries::RestoreTelemetry(stats, rejects);
		Log("support ray: %08X frame %u wheel %u from %.5f/%.5f/%.5f to %.5f/%.5f/%.5f filter %08X hit/complete/support %u/%u/%u fraction %.8f actor %08X body %08X normal %.6f/%.6f/%.6f vertical hit/complete/support %u/%u/%u fraction %.8f selected %u z %.5f body %08X candidates %u reject self/actor/dynamic/invalid %u/%u/%u/%u fail budget/busy %u/%u",
			sample.vehicle, context.frame, sample.wheel,
			request.from.x, request.from.y, request.from.z, request.to.x, request.to.y, request.to.z,
			request.filterInfo, sample.hit, sample.complete, sample.support, sample.fraction,
			sample.actor, static_cast<uint32_t>(sample.body), sample.normal[0], sample.normal[1], sample.normal[2],
			hit, complete, support, fraction, selected, height, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(trace.body)),
			trace.candidates, trace.selfRejected, trace.actorRejected, trace.dynamicRejected,
			trace.invalid, trace.budget, trace.busy);
	}
}
