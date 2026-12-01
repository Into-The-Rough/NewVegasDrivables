#pragma once

namespace Drivables::HorseCoatWeather
{
	enum class Exposure { Unknown, Covered, Open };
	bool Raining();
	unsigned ContextRevision();
	Exposure Probe(unsigned refID, float scale);
}
