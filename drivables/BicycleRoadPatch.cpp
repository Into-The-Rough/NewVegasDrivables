#include "drivables/BicycleRoadPatch.h"
#include <algorithm>
#include <cmath>

namespace Drivables::BicycleRoadPatch {
	constexpr uint32_t kGeometries = 128, kTriangles = 4096, kReads = 32768;
	constexpr float kExtent = 192;

	struct Triangle {
		NiVector3 a, b, c;
		float minX, minY, maxX, maxY, normal;
	};

	struct Geometry {
		NiTriBasedGeom* object;
		uint32_t first, count;
		bool complete;
	};

	struct Storage {
		Geometry geometries[kGeometries];
		Triangle triangles[kTriangles];
		uint32_t geometryCount = 0, triangleCount = 0;
		float x = 0, y = 0;
		bool busy = false, centred = false;
	};

	static Storage s_storage;

	struct VertexStream {
		const uint8_t* data = nullptr;
		uint32_t stride = 0;
		uint8_t packed = 0, pad[3] = {};
	};

	static_assert(offsetof(VertexStream, stride) == 0x04);
	static_assert(offsetof(VertexStream, packed) == 0x08);
	static_assert(sizeof(VertexStream) == 0x0C);

	class Vertices {
		NiGeometryData* geometry;
		bool locked = false;

	public:
		VertexStream stream;

		explicit Vertices(NiGeometryData* data) : geometry(data)
		{
			if (data->vertices) {
				stream.data = (const uint8_t*)data->vertices;
				stream.stride = sizeof(NiVector3);
			} else {
				//native pick locks the additional vertex stream and releases only its own lock
				locked = ThisCall<bool>(0xA67360, data, 1);
				ThisCall(0xA67410, data, &stream);
			}
		}

		~Vertices()
		{
			if (locked) ThisCall(0xA673D0, geometry);
		}
	};

	Cache::Cache()
	{
		if (s_storage.busy) return;
		storage = &s_storage;
		storage->busy = true;
		storage->centred = false;
		storage->geometryCount = storage->triangleCount = 0;
	}

	Cache::~Cache()
	{
		if (storage) storage->busy = false;
	}

	static bool Finite(const NiVector3& point)
	{
		return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
	}

	static bool Build(Storage& storage, Geometry& record, uint32_t& reads)
	{
		auto* geometry = record.object;
		auto* data = (NiTriBasedGeomData*)geometry->geometryData;
		if (!data || geometry->skinInstance || geometry->GetSegmentedTriShape()
			|| !std::isfinite(geometry->m_transformWorld.scale) || geometry->m_transformWorld.scale <= 0) return false;
		uint32_t count = data->GetNumTriangles();
		if (count > kReads - reads) return false;
		Vertices vertices(data);
		if (!vertices.stream.data || vertices.stream.packed || vertices.stream.stride < sizeof(NiVector3)
			|| vertices.stream.stride > 4096) return false;
		for (uint32_t i = 0; i < count; ++i) {
			++reads;
			uint16_t indices[3];
			//0xa7b720 and 0xa75e40 implement the sdk +0xac triangle-index virtual
			data->Unk_2B(i, (UInt32)&indices[0], (UInt32)&indices[1], (UInt32)&indices[2]);
			NiVector3 points[3];
			for (uint32_t v = 0; v < 3; ++v) {
				if (indices[v] >= data->numVertices) return false;
				auto* vertex = (const NiVector3*)(vertices.stream.data + indices[v] * vertices.stream.stride);
				auto& transform = geometry->m_transformWorld;
				points[v].SetPS(transform.rotate * _mm_mul_ps(_mm_set_ps(0, vertex->z, vertex->y, vertex->x), _mm_set_ps1(transform.scale)));
				points[v].x += transform.translate.x;
				points[v].y += transform.translate.y;
				points[v].z += transform.translate.z;
				if (!Finite(points[v])) return false;
			}
			Triangle tri{points[0], points[1], points[2]};
			tri.minX = (std::min)({tri.a.x, tri.b.x, tri.c.x});
			tri.maxX = (std::max)({tri.a.x, tri.b.x, tri.c.x});
			tri.minY = (std::min)({tri.a.y, tri.b.y, tri.c.y});
			tri.maxY = (std::max)({tri.a.y, tri.b.y, tri.c.y});
			if (tri.maxX < storage.x - kExtent || tri.minX > storage.x + kExtent
				|| tri.maxY < storage.y - kExtent || tri.minY > storage.y + kExtent) continue;
			float ax = tri.b.x - tri.a.x, ay = tri.b.y - tri.a.y, az = tri.b.z - tri.a.z;
			float bx = tri.c.x - tri.a.x, by = tri.c.y - tri.a.y, bz = tri.c.z - tri.a.z;
			float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
			if (nz <= 0) continue;
			tri.normal = nz / std::sqrt(nx * nx + ny * ny + nz * nz);
			if (storage.triangleCount == kTriangles) return false;
			storage.triangles[storage.triangleCount++] = tri;
			++record.count;
		}
		return true;
	}

	bool Cache::Query(NiTriBasedGeom* geometry, float x, float y, float ceiling, float& height, float& normal)
	{
		if (!storage || !geometry || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(ceiling)) return false;
		if (!storage->centred) {
			storage->x = x;
			storage->y = y;
			storage->centred = true;
		}
		if (std::fabs(x - storage->x) > kExtent || std::fabs(y - storage->y) > kExtent) return false;
		Geometry* record = nullptr;
		for (uint32_t i = 0; i < storage->geometryCount; ++i)
			if (storage->geometries[i].object == geometry) record = &storage->geometries[i];
		if (!record) {
			if (storage->geometryCount == kGeometries) return false;
			record = &storage->geometries[storage->geometryCount++];
			*record = {geometry, storage->triangleCount, 0, false};
			record->complete = Build(*storage, *record, reads);
			if (!record->complete) storage->triangleCount = record->first;
		}
		if (!record->complete) return false;
		NiVector3 start(x, y, ceiling), down(0, 0, -1);
		for (uint32_t i = 0; i < record->count; ++i) {
			const auto& tri = storage->triangles[record->first + i];
			if (x < tri.minX || x > tri.maxX || y < tri.minY || y > tri.maxY) continue;
			NiVector3 hit;
			float distance, u, v;
			++tests;
			//native pick's front-facing ray/triangle primitive, cdecl with ten arguments
			if (CdeclCall<bool>(0xEADB90, &start, &down, &tri.a, &tri.b, &tri.c,
					true, &hit, &distance, &u, &v)
				&& std::isfinite(hit.z) && hit.z > height) {
				height = hit.z;
				normal = tri.normal;
			}
		}
		return true;
	}
}
