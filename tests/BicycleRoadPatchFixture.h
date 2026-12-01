#pragma once
#include "drivables/BicycleRoadPatch.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <xmmintrin.h>

using UInt32 = uintptr_t;

struct NiVector3 {
	float x = 0, y = 0, z = 0;
	NiVector3() = default;

	NiVector3(float x, float y, float z) : x(x), y(y), z(z) {}

	void SetPS(__m128 value)
	{
		float lanes[4];
		_mm_storeu_ps(lanes, value);
		x = lanes[0];
		y = lanes[1];
		z = lanes[2];
	}
};

struct NiMatrix33 {
	float rows[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

	__m128 operator*(__m128 value) const
	{
		float v[4], out[3] = {};
		_mm_storeu_ps(v, value);
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c) out[r] += rows[r][c] * v[c];
		return _mm_set_ps(0, out[2], out[1], out[0]);
	}
};

struct NiTransform {
	NiMatrix33 rotate;
	NiVector3 translate;
	float scale = 1;
};

struct NiGeometryData {
	NiVector3* vertices = nullptr;
	uint32_t numVertices = 0;
	const uint8_t* stream = nullptr;
	uint32_t stride = 12;
	uint8_t packed = 0;
	bool locked = false;
	int locks = 0, unlocks = 0;
};

struct NiTriBasedGeomData : NiGeometryData {
	std::vector<std::array<uint16_t, 3>> triangles;

	uint32_t GetNumTriangles() const { return triangles.size(); }

	void Unk_2B(uint32_t i, UInt32 a, UInt32 b, UInt32 c)
	{
		*(uint16_t*)a = triangles.at(i)[0];
		*(uint16_t*)b = triangles.at(i)[1];
		*(uint16_t*)c = triangles.at(i)[2];
	}
};

class NiTriBasedGeom {
public:
	NiTriBasedGeomData* geometryData = nullptr;
	void* skinInstance = nullptr;
	NiTransform m_transformWorld;
	bool segmented = false;

	bool GetSegmentedTriShape() { return segmented; }
};

template<class Result> Result ThisCall(uint32_t address, NiGeometryData* data, int readOnly)
{
	assert(address == 0xA67360 && readOnly == 1);
	if (data->locked) return false;
	data->locked = true;
	++data->locks;
	return true;
}

template<class Stream> void ThisCall(uint32_t address, NiGeometryData* data, Stream* stream)
{
	assert(address == 0xA67410 && data->locked);
	stream->data = data->stream;
	stream->stride = data->stride;
	stream->packed = data->packed;
}

inline void ThisCall(uint32_t address, NiGeometryData* data)
{
	assert(address == 0xA673D0 && data->locked);
	data->locked = false;
	++data->unlocks;
}

template<class Result> Result CdeclCall(uint32_t address, const NiVector3* start, const NiVector3* down,
	const NiVector3* a, const NiVector3* b, const NiVector3* c, bool frontOnly,
	NiVector3* hit, float* distance, float* u, float* v)
{
	assert(address == 0xEADB90 && frontOnly && down->x == 0 && down->y == 0 && down->z == -1);
	double ax = b->x - a->x, ay = b->y - a->y, bx = c->x - a->x, by = c->y - a->y;
	double determinant = ax * by - ay * bx;
	if (determinant < 0.00001) return false;
	double x = start->x - a->x, y = start->y - a->y;
	double du = (x * by - y * bx) / determinant, dv = (ax * y - ay * x) / determinant;
	if (du < 0 || dv < 0 || du + dv > 1) return false;
	double z = a->z + du * (b->z - a->z) + dv * (c->z - a->z);
	if (z > start->z) return false;
	*u = du;
	*v = dv;
	*distance = start->z - z;
	*hit = {start->x, start->y, float(z)};
	return true;
}

struct Mesh {
	std::vector<NiVector3> vertices;
	NiTriBasedGeomData data;
	NiTriBasedGeom geometry;

	void Add(NiVector3 a, NiVector3 b, NiVector3 c)
	{
		assert(vertices.size() + 3 < 65536);
		uint16_t i = vertices.size();
		vertices.insert(vertices.end(), {a, b, c});
		data.triangles.push_back({i, uint16_t(i + 1), uint16_t(i + 2)});
		data.vertices = vertices.data();
		data.numVertices = vertices.size();
		geometry.geometryData = &data;
	}
};
