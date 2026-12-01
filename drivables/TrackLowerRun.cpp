#include "nvse/GameObjects.h"
#include "drivables/TrackLowerRun.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include <cmath>

namespace Drivables::Tracks {
	static bool ToRoot(NiAVObject* node, UInt8* root, NiVector3& p)
	{
		for (; node; node = node->m_parent) {
			if ((UInt8*)node == root) return true;
			const NiTransform& local = node->m_transformLocal;
			if (!std::isfinite(local.scale) || local.scale <= 0) return false;
			NiVector3 v(local.rotate.MultiplyVector(_mm_set_ps(0, p.z, p.y, p.x)));
			p.x = local.translate.x + local.scale * v.x;
			p.y = local.translate.y + local.scale * v.y;
			p.z = local.translate.z + local.scale * v.z;
		}
		return false;
	}

	//the parked pose lowers the hull until the four support empties stand a wheel radius over the ground
	static bool SupportGround(UInt8* root, const Config& config, float& ground)
	{
		float sum = 0;
		unsigned count = 0;
		for (unsigned w = 0; w < 4; w++) {
			auto* node = (NiAVObject*)FindWheelNode(root, kWheelNames6[w]);
			if (!node) continue;
			NiVector3 p = node->m_transformLocal.translate;
			if (!ToRoot(node->m_parent, root, p)) return false;
			sum += p.z - (w < 2 ? config.wheelRadF : config.wheelRadR);
			count++;
		}
		if (!count) return false;
		ground = sum / count;
		return std::isfinite(ground);
	}

	bool LowerRun(UInt8* root, const Config& config, NiAVObject* const* links, const NiVector3* rest, unsigned count,
		BeltRun& run)
	{
		run.count = 0;
		run.rear = -EffectiveDynamicsRearDistance(config);
		run.front = EffectiveDynamicsFrontDistance(config);
		run.ground = 0;
		if (!root || !links || !rest || !count || count > TrackBelt::kMaxPoints || !links[0]) return false;
		NiAVObject* parent = links[0]->m_parent;
		if (!parent || !SupportGround(root, config, run.ground)) return false;
		TrackBelt::Vector points[TrackBelt::kMaxPoints];
		for (unsigned i = 0; i < count; i++) {
			if (!links[i] || links[i]->m_parent != parent) return false;
			NiVector3 p = rest[i];
			if (!ToRoot(parent, root, p)) return false;
			points[i] = {p.x, p.y, p.z - run.ground};
		}
		run.count = TrackBelt::Run(points, count, run.rear, run.front, config.trackBeltThickness, run.stations);
		return run.count != 0;
	}

	void LogLowerRun(UInt32 vehicle, const BeltRun (&runs)[2])
	{
		char text[2][160];
		for (unsigned side = 0; side < 2; side++) {
			const BeltRun& run = runs[side];
			char letter = side ? 'R' : 'L';
			if (!run.count) {
				sprintf_s(text[side], "%c none", letter);
				continue;
			}
			const TrackBelt::Station* low = &run.stations[0];
			for (unsigned i = 1; i < run.count; i++)
				if (run.stations[i].point.z < low->point.z) low = &run.stations[i];
			const TrackBelt::Vector& tail = run.stations[0].point;
			const TrackBelt::Vector& nose = run.stations[run.count - 1].point;
			sprintf_s(text[side], "%c %u span %.1f..%.1f low %.2f@%.1f tail %.2f@%.1f nose %.2f@%.1f", letter,
				run.count, run.rear, run.front, low->point.z, low->point.x, tail.z, tail.x, nose.z, nose.x);
		}
		Log("tracks: %08X lower run ground %.2f/%.2f %s %s", vehicle, runs[0].ground, runs[1].ground, text[0],
			text[1]);
	}
}
