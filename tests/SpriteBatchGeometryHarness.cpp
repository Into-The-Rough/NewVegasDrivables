#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <new>
#include <limits>
#include <unordered_map>

static unsigned failAllocation = 0;
static std::unordered_map<void*, size_t> allocations;

template<class T> T* Ni_Alloc(size_t count = 1)
{
	if (failAllocation && !--failAllocation) return nullptr;
	auto memory = static_cast<T*>(std::malloc(count * sizeof(T)));
	if (memory) allocations[memory] = count * sizeof(T);
	return memory;
}

template<class T> void Ni_Free(T* memory, size_t count = 1)
{
	if (!memory) return;
	assert(allocations.at(memory) == count * sizeof(T));
	allocations.erase(memory);
	std::free(memory);
}

struct NiVector3 { float x, y, z; };

struct NiPoint2 { float x, y; };

struct NiColorAlpha { float r, g, b, a; };

struct NiTriangle { uint16_t a, b, c; };
struct NiTriShapeData;

struct NiGeometryData {
	enum {
		eData_NBT = 0x1000,
		eData_UVSet = 1,
		eKeep_All = 0x3F,
		eConsistency_Mutable = 0
	};

	unsigned numVertices = 0, dataFlags = 0, keepFlags = 0, compressFlags = 0;
	unsigned vertexCount = 0, triangleCount = 0;
	NiVector3 *vertices = nullptr, *normals = nullptr;
	NiColorAlpha* vertexColors = nullptr;
	NiPoint2* uvCoords = nullptr;
	void* additionalData = nullptr;
	virtual NiTriShapeData* GetShapeData() = 0;

	void SetConsistency(unsigned flags) { assert(flags == eConsistency_Mutable); }

	void SetVertexCount(uint16_t count) { vertexCount = count; }
};

struct NiTriShapeData : NiGeometryData {
	unsigned numTriangles = 0, trianglePoints = 0;
	NiTriangle* triangles = nullptr;

	NiTriShapeData* GetShapeData() override { return this; }

	void Unk_29(unsigned count) { triangleCount = count; }
};

struct NiGeometry {
	void* skinInstance = nullptr;
	NiGeometryData* geometryData = nullptr;
	void* m_controller = nullptr;

	void SetGeometryData(NiGeometryData* data) { geometryData = data; }
};

template<class Result, class T> Result ThisCall(uintptr_t address, T* memory, unsigned capacity,
	NiVector3* vertices, NiVector3* normals, NiColorAlpha* colors, NiPoint2* uv,
	unsigned uvSets, uint32_t nbt, unsigned triangles, NiTriangle* indices, unsigned activeVertices, unsigned activeTriangles)
{
	assert(address == 0xA816A0 && uvSets == 1 && nbt == 0x1000);
	assert(capacity == activeVertices && triangles == activeTriangles);
	auto data = new (memory) T;
	data->numVertices = capacity;
	data->numTriangles = triangles;
	data->trianglePoints = triangles * 3;
	data->vertices = vertices;
	data->normals = normals;
	data->vertexColors = colors;
	data->uvCoords = uv;
	data->triangles = indices;
	data->dataFlags = uvSets | nbt;
	return data;
}

#include "SpriteBatchGeometryProduction.inl"

int main()
{
	namespace Batch = Drivables::SpriteBatchGeometry;
	constexpr unsigned quads = 8, vertices = quads * 4;
	NiVector3 positions[vertices]{}, frames[vertices * 3]{};
	NiPoint2 uv[vertices]{};
	NiColorAlpha colors[vertices]{};
	NiTriangle triangles[quads * 2]{};
	for (unsigned i = 0; i < vertices; ++i) {
		positions[i] = {float(i), float(i * 2), float(i * 3)};
		uv[i] = {float(i), float(i * 2)};
		colors[i] = {float(i), 1, 0, 1};
	}
	for (unsigned i = 0; i < vertices * 3; ++i) frames[i] = {float(i), float(i * 2), float(i * 3)};
	for (unsigned q = 0; q < quads; ++q) {
		uint16_t base = q * 4;
		triangles[q * 2] = {base, uint16_t(base + 1), uint16_t(base + 2)};
		triangles[q * 2 + 1] = {base, uint16_t(base + 2), uint16_t(base + 3)};
	}
	NiTriShapeData source;
	source.numVertices = vertices;
	source.numTriangles = quads * 2;
	source.trianglePoints = quads * 6;
	source.dataFlags = 0x1001;
	source.vertices = positions;
	source.normals = frames;
	source.uvCoords = uv;
	source.vertexColors = colors;
	source.triangles = triangles;
	NiGeometry shape{nullptr, &source};
	for (unsigned failure = 1; failure <= 6; ++failure) {
		failAllocation = failure;
		assert(!Batch::Create(&shape, quads));
		assert(allocations.empty() && shape.geometryData == &source);
	}
	for (bool colored : {false, true}) {
		source.vertexColors = colored ? colors : nullptr;
		assert(Batch::Create(&shape, quads));
		auto data = static_cast<Batch::DynamicData*>(shape.geometryData);
		assert(data != &source && data->vertexCount == 0 && data->triangleCount == 0);
		assert(!std::memcmp(data->vertices, positions, sizeof(positions)));
		assert(!std::memcmp(data->normals, frames, sizeof(frames)));
		assert(!std::memcmp(data->uvCoords, uv, sizeof(uv)));
		assert(!std::memcmp(data->triangles, triangles, sizeof(triangles)));
		if (colored) assert(!std::memcmp(data->vertexColors, colors, sizeof(colors)));
		for (unsigned count : {8, 1, 7, 0, 8}) {
			Batch::SetCount(data, count);
			assert(data->vertexCount == count * 4 && data->triangleCount == count * 2);
			assert(data->numVertices == vertices && data->numTriangles == quads * 2);
			assert(data->normals[vertices].x == frames[vertices].x);
			assert(data->normals[vertices * 2].x == frames[vertices * 2].x);
		}
		data->vertices[0].x = -1;
		assert(positions[0].x == 0);
		Ni_Free(data->vertices, vertices);
		Ni_Free(data->normals, vertices * 3);
		Ni_Free(data->vertexColors, vertices);
		Ni_Free(data->uvCoords, vertices);
		Ni_Free(data->triangles, quads * 2);
		Ni_Free(data);
		shape.geometryData = &source;
		assert(allocations.empty());
	}
	triangles[0].a = 7;
	assert(!Batch::Create(&shape, quads) && allocations.empty());
	triangles[0].a = 0;
	source.dataFlags = 1;
	assert(!Batch::Create(&shape, quads) && allocations.empty());
	source.dataFlags = 0x1001;
	shape.skinInstance = &source;
	assert(!Batch::Create(&shape, quads) && allocations.empty());
	puts("sprite geometry: private arrays, allocation failures, topology, active counts and capacity strides passed");
}
