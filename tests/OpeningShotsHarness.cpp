#include "../drivables/SealedCabPolicy.h"
#include "../drivables/TravellingShotPolicy.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace Drivables::SealedCab;
using namespace Drivables::TravellingShots;

constexpr float kLength = 4096.0f;
constexpr std::uint32_t kHull = 1;

struct Collidable {
	std::uint8_t bytes[0x20] = {};
	std::uint32_t owner = kHull;
};

static std::uint32_t OwnerOf(const std::uint8_t* root)
{
	return reinterpret_cast<const Collidable*>(root)->owner;
}

static float Number(std::istringstream& row)
{
	std::string word;
	row >> word;
	return word == "inf" ? INFINITY : std::stof(word);
}

//a ray per row as distances along it: lost panes, hull contacts, lost pane, shown surface, shown from the muzzle, bone
int main()
{
	std::string line;
	while (std::getline(std::cin, line)) {
		std::istringstream row(line);
		unsigned lost = 0, count = 0;
		row >> lost >> count;
		Collidable hull;
		std::vector<std::uint8_t> hits(count * kHitStride, 0);
		std::vector<float> fractions(count);
		for (unsigned i = 0; i < count; i++) {
			fractions[i] = Number(row) / kLength;
			const std::uint8_t* root = hull.bytes;
			std::memcpy(hits.data() + i * kHitStride + kHitFraction, &fractions[i], sizeof(float));
			std::memcpy(hits.data() + i * kHitStride + kHitRootCollidable, &root, sizeof(root));
		}
		const float pane = Number(row), solid = Number(row), muzzleSolid = Number(row), bone = Number(row);
		const std::int32_t records = (std::int32_t)count;
		std::string outcome = "pass";
		for (unsigned i = 0; i < count; i++) {
			const float distance = fractions[i] * kLength;
			if (bone < distance) break;
			if (bone < INFINITY) {
				if (CabOpen(muzzleSolid, bone)) break;
				outcome = "stop " + std::to_string(i);
				break;
			}
			float first = kLength * NearestOwnedFraction(hits.data(), records, kHull, -1.0f, 0.0f, OwnerOf);
			if (!(first < distance)) first = distance;
			const float later = solid < INFINITY
				? kLength * NearestOwnedFraction(hits.data(), records, kHull, fractions[i], solid / kLength, OwnerOf)
				: INFINITY;
			if (lost && EntersOpening(first, pane) && OpeningPasses(distance, solid, later)) continue;
			outcome = "stop " + std::to_string(i);
			break;
		}
		if (outcome == "pass" && bone < INFINITY) outcome = "occupant";
		std::printf("%s\n", outcome.c_str());
	}
	return 0;
}
