#pragma once
struct NiVector3;

//where a rider with no hunt may appear: on the world's catalogued journey and patrol roads, so a place no road
//reaches gets none

namespace Drivables::SpawnRoads {
	//road points of the player's world between the two reaches of the origin, known tells whether the world has
	//catalogued roads at all
	unsigned Near(const NiVector3& origin, float minReach, float maxReach, NiVector3* out, unsigned max, bool* known);
}
