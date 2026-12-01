#pragma once

struct NiVector3;

//the generic people vanilla and mods placed in the loaded exterior cells, by kind, for road spawns to draw from
namespace Drivables::PlacementCensus {
	//kinds are rows of CensusKinds, a placement no row matches is unrecognised
	constexpr int kUnrecognised = -1;

	struct Pick {
		unsigned placement = 0; //the placed reference drawn
		unsigned base = 0; //its original npc base or leveled list, the engine resolves either when placed
		int kind = kUnrecognised;
	};

	//bDebugCensus logs every placement in testing builds
	void Configure(bool logging);
	void Update(float dt);
	void OnWorldReset();
	const char* KindName(int kind);
	//one placement within reach of the centre, nearer ones weighing more, enabled right now, of the kind
	//asked for or any kind when it is kUnrecognised. roll is uniform in [0,1)
	bool Draw(const NiVector3& centre, float reach, int kind, double roll, Pick* out);
	unsigned RecordCount();
}
