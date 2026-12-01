#pragma once
#include <cstdint>

//riderless horses the plugin created that nothing owns any more, picked up when seen and handed to the
//leftovers as abandoned once they have gone unclaimed for a while
namespace Drivables::OrphanHorses {
	void Note(uint32_t horseRefID);
	void Update(float dt);
	void Clear();
}
