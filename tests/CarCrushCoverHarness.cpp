#include "../dynamics/CarCrushField.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <vector>

using namespace CarCrushField;
using Triangle = std::array<Vector, 3>;

static void Reference(Grid& grid, Vector a, Vector b, Vector c)
{
	float det = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
	if (std::fabs(det) < 1e-6f) return;
	for (unsigned i = 0; i < kCells; ++i) {
		auto p = Point(grid, i);
		float u = ((b.y - c.y) * (p.x - c.x) + (c.x - b.x) * (p.y - c.y)) / det;
		float v = ((c.y - a.y) * (p.x - c.x) + (a.x - c.x) * (p.y - c.y)) / det;
		if (u < -.0001f || v < -.0001f || u + v > 1.0001f) continue;
		float z = u * a.z + v * b.z + (1 - u - v) * c.z;
		if (!grid.covered[i] || z > grid.top[i]) grid.top[i] = z;
		grid.covered[i] = true;
	}
}

static void Equal(const Grid& a, const Grid& b)
{
	assert(!std::memcmp(a.covered, b.covered, sizeof a.covered));
	assert(!std::memcmp(a.top, b.top, sizeof a.top));
	assert(!std::memcmp(a.amount, b.amount, sizeof a.amount));
}

static void Check(const Grid& bounds, const Triangle& triangle)
{
	auto old = bounds, next = bounds;
	Reference(old, triangle[0], triangle[1], triangle[2]);
	const Coverage coverage(next);
	Cover(next, coverage, triangle[0], triangle[1], triangle[2]);
	if (std::memcmp(old.covered, next.covered, sizeof old.covered) || std::memcmp(old.top, next.top, sizeof old.top)) {
		std::fprintf(stderr, "bounds %.9g %.9g / %.9g %.9g\n", bounds.minimum.x, bounds.minimum.y, bounds.maximum.x, bounds.maximum.y);
		for (auto p : triangle) std::fprintf(stderr, "triangle %.9g %.9g %.9g\n", p.x, p.y, p.z);
		for (unsigned i = 0; i < kCells; ++i)
			if (old.covered[i] != next.covered[i]) std::fprintf(stderr, "coverage %u: %u != %u\n", i, old.covered[i], next.covered[i]);
	}
	Equal(old, next);
}

static void IndependentFields()
{
	Grid first, second;
	first.minimum = {-100, -60, 0};
	first.maximum = {100, 60, 80};
	second.minimum = {-20, -10, 0};
	second.maximum = {40, 30, 50};
	auto expectedFirst = first, expectedSecond = second;
	const Coverage firstCoverage(first), secondCoverage(second);
	const Triangle triangles[] = {{Vector{-90, -50, 10}, Vector{90, -50, 30}, Vector{0, 50, 60}}, {Vector{-15, -5, 45}, Vector{35, -5, 15}, Vector{0, 25, 35}}};
	for (const auto& t : triangles) {
		Cover(first, firstCoverage, t[0], t[1], t[2]);
		Cover(second, secondCoverage, t[0], t[1], t[2]);
		Reference(expectedFirst, t[0], t[1], t[2]);
		Reference(expectedSecond, t[0], t[1], t[2]);
	}
	Equal(first, expectedFirst);
	Equal(second, expectedSecond);
	first = Grid{};
	first.minimum = second.minimum;
	first.maximum = second.maximum;
	expectedFirst = first;
	const Coverage resized(first);
	for (const auto& t : triangles) {
		Cover(first, resized, t[0], t[1], t[2]);
		Reference(expectedFirst, t[0], t[1], t[2]);
	}
	Equal(first, expectedFirst);
}

template<class T> static T Read(std::ifstream& stream)
{
	T value;
	stream.read(reinterpret_cast<char*>(&value), sizeof value);
	assert(stream);
	return value;
}

static std::vector<Triangle> Asset(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	assert((Read<std::array<char, 4>>(file) == std::array<char, 4>{'C', 'C', 'R', 'S'}));
	auto version = Read<uint32_t>(file), count = Read<uint32_t>(file);
	assert(version == 1 || version == 2);
	file.seekg(160, std::ios::cur);
	std::vector<Triangle> triangles;
	for (unsigned shape = 0; shape < count; ++shape) {
		Read<std::array<char, 64>>(file);
		auto vertices = Read<uint16_t>(file);
		Read<uint16_t>(file);
		auto strips = Read<uint16_t>(file), flags = Read<uint16_t>(file);
		auto colours = Read<uint8_t>(file);
		file.seekg(19, std::ios::cur);
		auto points = Read<uint32_t>(file);
		if (version == 2) file.seekg(36, std::ios::cur);
		std::vector<Vector> rest(vertices);
		for (auto& v : rest) v = Read<Vector>(file);
		file.seekg(vertices * (12 * ((flags & 0x1000) ? 3 : 1) + (colours ? 16 : 0) + 8), std::ios::cur);
		std::vector<uint16_t> lengths(strips), indices(points);
		for (auto& n : lengths) n = Read<uint16_t>(file);
		for (auto& n : indices) n = Read<uint16_t>(file);
		unsigned offset = 0;
		if (strips) {
			for (auto length : lengths) {
				for (unsigned j = 2; j < length; ++j)
					triangles.push_back({rest.at(indices[offset + j - 2]), rest.at(indices[offset + j - 1]), rest.at(indices[offset + j])});
				offset += length;
			}
			assert(offset == points);
		} else {
			assert(points % 3 == 0);
			for (unsigned i = 0; i < points; i += 3)
				triangles.push_back({rest.at(indices[i]), rest.at(indices[i + 1]), rest.at(indices[i + 2])});
		}
	}
	return triangles;
}

int main(int argc, char** argv)
{
	assert(argc == 2);
	IndependentFields();
	uint64_t tested = 0;
	unsigned assets = 0;
	double oldMs = 0, nextMs = 0;
	for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
		if (entry.path().extension() != ".ccrush") continue;
		auto triangles = Asset(entry.path());
		++assets;
		for (unsigned pose = 0; pose < 4; ++pose) {
			auto rotated = triangles;
			Grid grid;
			grid.minimum = {1e30f, 1e30f, 1e30f};
			grid.maximum = {-1e30f, -1e30f, -1e30f};
			for (auto& triangle : rotated)
				for (auto& p : triangle) {
					if (pose == 1) p = {p.z, p.y, -p.x};
					if (pose == 2) p = {p.x, -p.z, p.y};
					if (pose == 3) p = {.6f * p.x - .8f * p.y, .8f * p.x + .6f * p.y, p.z};
					grid.minimum.x = std::min(grid.minimum.x, p.x);
					grid.minimum.y = std::min(grid.minimum.y, p.y);
					grid.maximum.x = std::max(grid.maximum.x, p.x);
					grid.maximum.y = std::max(grid.maximum.y, p.y);
				}
			for (const auto& triangle : rotated) {
				Check(grid, triangle);
				++tested;
			}
			auto old = grid, next = grid;
			auto start = std::chrono::steady_clock::now();
			for (const auto& t : rotated) Reference(old, t[0], t[1], t[2]);
			auto middle = std::chrono::steady_clock::now();
			const Coverage coverage(next);
			for (const auto& t : rotated) Cover(next, coverage, t[0], t[1], t[2]);
			auto end = std::chrono::steady_clock::now();
			oldMs += std::chrono::duration<double, std::milli>(middle - start).count();
			nextMs += std::chrono::duration<double, std::milli>(end - middle).count();
			Equal(old, next);
		}
	}
	std::mt19937 random(908011618);
	std::uniform_real_distribution<float> value(-1000, 1000);
	Grid grid;
	grid.minimum = {-100, -60, 0};
	grid.maximum = {100, 60, 80};
	for (unsigned i = 0; i < 100000; ++i) {
		Triangle triangle;
		for (auto& p : triangle) p = {value(random), value(random), value(random)};
		if (i % 3 == 0) triangle[2] = Add(triangle[0], Add(triangle[1], triangle[0], -1), .5f);
		if (i % 5 == 0) triangle[0] = Point(grid, i % kCells);
		if (i % 7 == 0) triangle[1] = Add(triangle[0], {.00001f, .00001f, 0}, 1);
		Check(grid, triangle);
		float scale = std::pow(10.f, (int)(i % 13) - 6);
		float shift = i % 2 ? value(random) * 10000 : 0;
		auto moved = grid;
		moved.minimum.x = grid.minimum.x * scale + shift;
		moved.minimum.y = grid.minimum.y * scale + shift;
		moved.maximum.x = grid.maximum.x * scale + shift;
		moved.maximum.y = grid.maximum.y * scale + shift;
		for (auto& p : triangle) {
			p.x = p.x * scale + shift;
			p.y = p.y * scale + shift;
		}
		Check(moved, triangle);
	}
	std::printf("PASS: %u assets, %llu triangle/pose comparisons, 200000 edge/degenerate/random/scaled cases; identical coverage and heights\n", assets, (unsigned long long)tested);
	std::printf("Host raster benchmark: exhaustive %.2f ms, bounded %.2f ms, %.2fx\n", oldMs, nextMs, oldMs / nextMs);
}
