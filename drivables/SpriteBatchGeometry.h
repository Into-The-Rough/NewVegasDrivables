#pragma once

class NiGeometry;
class NiGeometryData;

namespace Drivables::SpriteBatchGeometry {
	bool Create(NiGeometry* shape, unsigned quads);
	void SetCount(NiGeometryData* data, unsigned quads);
}
