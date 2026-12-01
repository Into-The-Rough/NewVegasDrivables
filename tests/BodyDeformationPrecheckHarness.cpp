#define main BodyDeformationRegressionMain
#include "BodyDeformationHarness.cpp"
#undef main
#include <array>
#include <chrono>

using namespace Drivables::BodyDeformation;

static bool Reference(NiNode& root, const BodyDent::Profile& profile, BodyDent::Field field,
	NiTriShapeData** original, Candidates& result, BodyDent::Field& accepted)
{
	for (unsigned i = 0; i < profile.count; ++i) {
		if (original[i]->numVertices != profile.parts[i].vertices
			|| original[i]->numTriangles != profile.parts[i].triangles) return false;
	}
	for (unsigned attempt = 0; attempt < 3; ++attempt) {
		result.Clear();
		bool retry = false;
		unsigned changed = 0;
		float highest = 0;
		for (unsigned i = 0; i < profile.count; ++i) {
			auto shape = root.parts.at(profile.parts[i].name);
			auto local = field;
			if (!ToShape(local, &root, shape)) return false;
			unsigned moved = 0;
			float peak = 0, total = 0;
			bool limited = false;
			auto data = Build(shape->geometryData->GetShapeData(), original[i], local, moved, peak, total, limited);
			if (!data) {
				if (!limited) return false;
				retry = true;
				break;
			}
			NiReplaceObject(&result.data[i], data);
			if (!moved) NiReplaceObject(&result.data[i], shape->geometryData);
			if (moved) ++changed;
			if (peak > highest) highest = peak;
		}
		if (!retry) {
			accepted = field;
			return changed && highest >= .25f;
		}
		field.depth *= .5f;
	}
	result.Clear();
	return false;
}

static void Equal(NiTriShapeData* a, NiTriShapeData* b)
{
	assert(a && b && a->numVertices == b->numVertices && a->numTriangles == b->numTriangles);
	unsigned n = a->numVertices;
	assert(!memcmp(a->vertices, b->vertices, n * sizeof(NiVector3)));
	assert(!memcmp(a->normals, b->normals, n * 3 * sizeof(NiVector3)));
	assert(!memcmp(a->uvCoords, b->uvCoords, n * sizeof(NiPoint2)));
	assert(!memcmp(a->triangles, b->triangles, a->numTriangles * sizeof(NiTriangle)));
	assert(!memcmp(&a->bounds, &b->bounds, sizeof(NiBound)));
	assert(bool(a->vertexColors) == bool(b->vertexColors));
	if (a->vertexColors) assert(!memcmp(a->vertexColors, b->vertexColors, n * sizeof(NiColorAlpha)));
}

static void Boundaries()
{
	NiNode root;
	NiTriShape shape;
	NiTriShapeData source, original;
	source.numVertices = original.numVertices = 1;
	source.numTriangles = original.numTriangles = 1;
	source.vertices = Ni_Alloc<NiVector3>();
	original.vertices = Ni_Alloc<NiVector3>();
	original.vertices[0] = {0, 0, 0};
	source.vertices[0] = {23.75f, 0, 0};
	BodyDent::Field field{{23.75f, 0, 0}, {100, 100, 100}, {1, 0, 0}, 2};
	assert(DisplacementLimited(&source, &original, field, &root, &shape, 0));
	source.vertices[0].x = field.center.x = 23.25f;
	assert(!DisplacementLimited(&source, &original, field, &root, &shape, 0));
	source.vertices[0].x = field.center.x = 26;
	field.direction.x = -1;
	assert(!DisplacementLimited(&source, &original, field, &root, &shape, 0));
	field.direction.x = 1;
	source.numVertices = 2;
	assert(!DisplacementLimited(&source, &original, field, &root, &shape, 0));
	source.numVertices = 1;
	root.m_transformWorld.scale = 0;
	assert(!DisplacementLimited(&source, &original, field, &root, &shape, 0));
	root.m_transformWorld.scale = 1;
	field.depth = std::numeric_limits<float>::quiet_NaN();
	assert(!DisplacementLimited(&source, &original, field, &root, &shape, 0));
	++s_generation;
	now = 100;
	RecordTiming(true, false, .5);
	RecordTiming(false, true, .2);
	assert(s_timing[0].calls == 1 && s_timing[1].calls == 1 && s_shortcuts == 1);
	RecordTiming(false, true, -1);
	assert(s_shortcuts == 1);
	++s_generation;
	RecordTiming(false, false, .1);
	assert(!s_timing[0].calls && s_timing[1].calls == 1 && !s_shortcuts);
	now += 5000;
	RecordTiming(true, false, .3);
	assert(!s_timing[0].calls && !s_timing[1].calls);
}

int main(int argc, char** argv)
{
	assert(argc == 2);
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	Boundaries();
	assert(!allocations && !models);
	std::vector<const BodyDent::Profile*> profiles;
	for (const auto& profile : BodyDent::kProfiles) profiles.push_back(&profile);
	profiles.push_back(&BodyDent::kPlaneProfile);
	profiles.push_back(&BodyDent::kB29Profile);
	unsigned totalShortcuts = 0, compared = 0;
	for (auto profile : profiles) {
		unsigned shortcuts = 0, acceptedCount = 0;
		{
			NiNode root;
			std::array<NiTriShape, BodyDent::kMaxParts> shapes;
			NiTriShapeData* original[BodyDent::kMaxParts]{};
			for (unsigned i = 0; i < profile->count; ++i) {
				std::string stem = std::string(argv[1]) + "/" + profile->name + "-" + std::to_string(i);
				std::ifstream input(stem + ".bin", std::ios::binary);
				unsigned n = 0, t = 0;
				NiBound bound;
				input.read((char*)&n, 4);
				input.read((char*)&t, 4);
				input.read((char*)&bound, sizeof(bound));
				assert(n && n <= kMaxVertices && t && t <= kMaxTriangles);
				auto data = NiTriShapeData::Create(n, Ni_Alloc<NiVector3>(n), Ni_Alloc<NiVector3>(n * 3),
					Ni_Alloc<NiColorAlpha>(n), Ni_Alloc<NiPoint2>(n), t, Ni_Alloc<NiTriangle>(t), 1, 0x1000);
				data->bounds = bound;
				input.read((char*)data->vertices, n * sizeof(NiVector3));
				input.read((char*)data->normals, n * 3 * sizeof(NiVector3));
				input.read((char*)data->triangles, t * sizeof(NiTriangle));
				assert(input);
				for (unsigned v = 0; v < n; ++v) {
					data->uvCoords[v] = {(float)v / n, .25f};
					data->vertexColors[v] = {.3f, .5f, .7f, .9f};
				}
				std::ifstream pose(stem + ".pose", std::ios::binary);
				pose.read((char*)&shapes[i].m_transformWorld, sizeof(NiTransform));
				assert(pose);
				shapes[i].SetGeometryData(data);
				original[i] = data;
				root.parts[profile->parts[i].name] = &shapes[i];
			}
			TESObjectREFR ref;
			ref.refID = 1;
			ref.root = &root;
			ref.profile = profile->id;
			forms[1] = &ref;
			const BodyDent::Vector points[] = {{175, 0, 75}, {-175, 0, 75}, {-70, 80, 75}, {-70, -80, 75}};
			const BodyDent::Vector normals[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
			for (unsigned side = 0; side < 4; ++side) {
				Repair(ref.refID);
				lamps = lampCalls = 0;
				for (unsigned hit = 0; hit < 32; ++hit) {
					BodyDent::Field field;
					if (profile == &BodyDent::kPlaneProfile || profile == &BodyDent::kB29Profile) {
						auto& pose = shapes[side % profile->count].m_transformWorld;
						auto center = original[side % profile->count]->bounds.center;
						NiVector3 world(pose.rotate.MultiplyVector(_mm_set_ps(0, center.z, center.y, center.x)));
						field = {BodyDent::Add(Read(pose.translate), Read(world), pose.scale), {180, 180, 180}, {0, 0, -1}, 6};
					} else {
						auto point = BodyDent::Add(profile->offset, BodyDent::Scale(points[side], profile->scale), 1);
						assert(BodyDent::Impact(*profile, point, normals[side], 12, 0, field));
					}
					now += 100;
					Request request;
					request.id = ref.refID;
					request.identity = (UInt32)&ref;
					request.tick = now;
					request.field = field;
					request.amount = field.depth / BodyDent::kDepth;
					Candidates expected;
					BodyDent::Field accepted;
					bool want = Reference(root, *profile, field, original, expected, accepted);
					NiGeometryData* before[BodyDent::kMaxParts]{};
					for (unsigned i = 0; i < profile->count; ++i) before[i] = shapes[i].geometryData;
					bool shortcut = false;
					unsigned allocationCount = totalAllocations, calls = lampCalls;
					bool got = Apply(request, &shortcut);
					assert(got == want);
					if (shortcut) {
						assert(!want && totalAllocations == allocationCount);
						++shortcuts;
					}
					if (got) {
						++acceptedCount;
						for (unsigned i = 0; i < profile->count; ++i) Equal(shapes[i].geometryData->GetShapeData(), expected.data[i]);
						assert(lampCalls == calls + bool(BodyDent::LampMask(*profile, accepted)));
					} else {
						for (unsigned i = 0; i < profile->count; ++i) assert(shapes[i].geometryData == before[i]);
						assert(lampCalls == calls);
					}
					++compared;
				}
			}
			Repair(1);
			for (unsigned i = 0; i < profile->count; ++i) assert(shapes[i].geometryData == original[i]);
			forms.clear();
			Reset();
		}
		assert(!allocations && !models);
		std::printf("%s: %u accepted, %u allocation-free refusals, unchanged buffers and repairs\n", profile->name, acceptedCount, shortcuts);
		totalShortcuts += shortcuts;
	}
	assert(totalShortcuts > 100);
	std::printf("PASS %u requests across %zu profiles, %u proven refusals\n", compared, profiles.size(), totalShortcuts);
}
