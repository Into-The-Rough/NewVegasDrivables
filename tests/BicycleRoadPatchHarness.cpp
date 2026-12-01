#include "tests/BicycleRoadPatchFixture.h"

//PRODUCTION

int main()
{
	using Drivables::BicycleRoadPatch::Cache;
	Mesh mesh;
	mesh.Add({-100, -100, -10}, {100, -100, 10}, {0, 100, 0});
	for (int i = 0; i < 3500; ++i) mesh.Add({1000, 1000, 0}, {1100, 1000, 0}, {1000, 1100, 0});
	{
		Cache cache;
		for (int i = 0; i < 156; ++i) {
			float x = (i % 39) - 19, h = -FLT_MAX, n = 0;
			assert(cache.Query(&mesh.geometry, x, 0, 20, h, n));
			assert(std::fabs(h - x * 0.1f) < 0.0001f && n > 0.99f);
		}
		assert(cache.Reads() == 3501 && cache.Tests() == 156);
		float h = -FLT_MAX, n = 0;
		Cache recursive;
		assert(!recursive.Query(&mesh.geometry, 0, 0, 20, h, n));
		assert(!cache.Query(&mesh.geometry, 500, 0, 20, h, n));
		printf("PASS repeated road samples: %u triangle reads + %u intersections versus 546156 full-mesh intersections\n", cache.Reads(), cache.Tests());
	}
	{
		Cache cache;
		float h = -FLT_MAX, n = 0;
		assert(cache.Query(&mesh.geometry, 0, 90, 20, h, n) && h == 0);
		h = -FLT_MAX;
		assert(cache.Query(&mesh.geometry, 90, 90, 20, h, n) && h == -FLT_MAX);
		assert(cache.Query(&mesh.geometry, 0, 0, -1, h, n) && h == -FLT_MAX);
	}
	mesh.data.triangles.resize(1);
	mesh.geometry.m_transformWorld.scale = 2;
	mesh.geometry.m_transformWorld.translate = {100, 200, 50};
	mesh.geometry.m_transformWorld.rotate = {{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}};
	{
		Cache cache;
		float h = -FLT_MAX, n = 0;
		assert(cache.Query(&mesh.geometry, 100, 220, 100, h, n) && std::fabs(h - 52) < 0.0001f);
	}
	mesh.geometry.m_transformWorld = {};
	Mesh high, steep, back;
	high.Add({-100, -100, 5}, {100, -100, 5}, {0, 100, 5});
	steep.Add({-100, -100, -295}, {100, -100, 305}, {0, 100, 5});
	back.Add({-100, -100, 10}, {0, 100, 10}, {100, -100, 10});
	{
		Cache cache;
		float h = -FLT_MAX, n = 0;
		assert(cache.Query(&mesh.geometry, 0, 0, 20, h, n));
		assert(cache.Query(&high.geometry, 0, 0, 20, h, n) && h == 5 && n == 1);
		assert(cache.Query(&back.geometry, 0, 0, 20, h, n) && h == 5);
		h = -FLT_MAX;
		assert(cache.Query(&steep.geometry, 0, 0, 20, h, n) && h == 5 && n < 0.5f);
	}
	auto unsupported = [&] {
		Cache cache;
		float h = -FLT_MAX, n = 0;
		assert(!cache.Query(&mesh.geometry, 0, 0, 20, h, n));
	};
	mesh.geometry.skinInstance = &mesh;
	unsupported();
	mesh.geometry.skinInstance = nullptr;
	mesh.geometry.segmented = true;
	unsupported();
	mesh.geometry.segmented = false;
	mesh.geometry.m_transformWorld.scale = -1;
	unsupported();
	mesh.geometry.m_transformWorld.scale = 1;
	mesh.data.triangles[0][0] = mesh.data.numVertices;
	unsupported();
	mesh.data.triangles[0][0] = 0;
	mesh.data.vertices = nullptr;
	unsupported();
	assert(mesh.data.locks == 1 && mesh.data.unlocks == 1);
	std::array<float, 12> strided = {-100, -100, -10, 999, 100, -100, 10, 999, 0, 100, 0, 999};
	mesh.data.stream = (const uint8_t*)strided.data();
	mesh.data.stride = 16;
	for (bool foreignLock : {false, true}) {
		mesh.data.locked = foreignLock;
		int before = mesh.data.unlocks;
		{
			Cache cache;
			float h = -FLT_MAX, n = 0;
			assert(cache.Query(&mesh.geometry, 0, 0, 20, h, n) && h == 0);
		}
		assert(mesh.data.locked == foreignLock && mesh.data.unlocks == before + !foreignLock);
	}
	mesh.data.locked = false;
	mesh.data.packed = 1;
	unsupported();
	assert(!mesh.data.locked && mesh.data.locks == mesh.data.unlocks);
	mesh.data.packed = 0;
	mesh.data.triangles.resize(40000, {0, 1, 2});
	unsupported();
	mesh.data.triangles.resize(5000, {0, 1, 2});
	unsupported();
	assert(!mesh.data.locked && mesh.data.locks == mesh.data.unlocks);
	puts("PASS road patch: slopes, edges/gaps, ceiling, transforms, overlapping/steep/back faces, scoped lifetime, unsupported geometry fallback, strided stream and lock ownership, capacity limits");
}
