#include "drivables/TravellingShotPolicy.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace Drivables::TravellingShots;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance = 0.001f) { return std::fabs(a - b) <= tolerance; }

struct Collidable {
	std::uint8_t bytes[0x20] = {};
	std::uint32_t owner = 0;

	Collidable(std::uint32_t layer, std::uint32_t ownerID) : owner(ownerID)
	{
		std::memcpy(bytes + kCollidableFilter, &layer, sizeof(layer));
	}
};

static void Hit(std::vector<std::uint8_t>& hits, float fraction, const Collidable* root,
	std::vector<std::int32_t> keys = {})
{
	const std::size_t base = hits.size();
	hits.resize(base + kHitStride, 0);
	std::uint8_t* hit = hits.data() + base;
	const float normal[3] = {0, 0, 1};
	std::memcpy(hit, normal, sizeof(normal));
	std::memcpy(hit + kHitFraction, &fraction, sizeof(fraction));
	for (std::uint32_t i = 0; i < kHitShapeKeyCount; i++) {
		const std::int32_t key = i < keys.size() ? keys[i] : kNoShapeKey;
		std::memcpy(hit + kHitShapeKeys + i * sizeof(key), &key, sizeof(key));
	}
	const std::uint8_t* pointer = root ? root->bytes : nullptr;
	std::memcpy(hit + kHitRootCollidable, &pointer, sizeof(pointer));
}

static std::uint32_t OwnerOf(const std::uint8_t* root)
{
	return reinterpret_cast<const Collidable*>(root)->owner;
}

static void ShotLines()
{
	ShotLine line;
	const float position[3] = {0, -200, 50}, contact[3] = {0, 0, 50}, motion[3] = {0, 1000, 0};
	Check(MakeShotLine(position, contact, motion, 150, line), "a moving round builds its line");
	Check(Near(line.direction[1], 1) && Near(line.origin[1], -Drivables::BonnetDamage::kShellReach),
		"the line backs up one shell reach along the motion");
	Check(Near(line.contactDistance, Drivables::BonnetDamage::kShellReach) && Near(line.length, Drivables::BonnetDamage::kShellReach + 300),
		"the line runs two hull radii past the contact");
	Check(Near(line.ContactFraction(), Drivables::BonnetDamage::kShellReach / (Drivables::BonnetDamage::kShellReach + 300)),
		"the contact fraction is backtrack over length");
	Check(Near(line.motionAngle, 0), "a line along the motion has no angle");

	const float shortPosition[3] = {10, 0, 0}, shortContact[3] = {40, 0, 0};
	Check(MakeShotLine(shortPosition, shortContact, motion, 100, line) && Near(line.contactDistance, 30)
			&& Near(line.origin[0], 10) && Near(line.motionAngle, 90),
		"a short segment backs up only to the round and logs its angle from the motion");

	const float still[3] = {5, 5, 5}, down[3] = {0, 0, -40};
	Check(MakeShotLine(still, still, down, 100, line) && Near(line.direction[2], -1)
			&& Near(line.origin[2], 5 + Drivables::BonnetDamage::kShellReach) && Near(line.contactDistance, Drivables::BonnetDamage::kShellReach),
		"a round with no segment falls back to its motion");
	const float none[3] = {0, 0, 0};
	Check(!MakeShotLine(still, still, none, 100, line), "no segment and no motion builds no line");
	Check(MakeShotLine(position, contact, none, 100, line) && line.motionAngle < 0,
		"a line without motion has no angle to report");

	const float nan = NAN, inf = INFINITY;
	const float badPosition[3] = {nan, 0, 0}, badContact[3] = {0, inf, 0}, badMotion[3] = {nan, 0, 0};
	Check(!MakeShotLine(badPosition, contact, motion, 100, line), "a non-finite position is rejected");
	Check(!MakeShotLine(position, badContact, motion, 100, line), "a non-finite contact is rejected");
	Check(!MakeShotLine(still, still, badMotion, 100, line), "a non-finite fallback motion is rejected");
	Check(!MakeShotLine(position, contact, motion, nan, line) && !MakeShotLine(position, contact, motion, inf, line)
			&& !MakeShotLine(position, contact, motion, 0, line) && !MakeShotLine(position, contact, motion, -5, line),
		"a non-finite or empty hull radius is rejected");
}

static void ContactProjection()
{
	ShotLine line;
	const float position[3] = {-120, 35, 80}, contact[3] = {30, -10, 60}, motion[3] = {1, 0, 0};
	Check(MakeShotLine(position, contact, motion, 90, line), "an oblique round builds its line");
	float length2 = 0, offLine = 0;
	for (unsigned a = 0; a < 3; a++) {
		length2 += line.direction[a] * line.direction[a];
		offLine += std::fabs(line.contact[a] - contact[a]);
	}
	Check(Near(length2, 1), "the line direction is unit");
	Check(offLine < 0.01f, "the projected contact is the engine contact");
	float point[3];
	LinePoint(line, line.contactDistance, point);
	Check(Near(point[0], line.contact[0]) && Near(point[1], line.contact[1]) && Near(point[2], line.contact[2]),
		"the contact sits at its fraction of the line");
	float step[3];
	for (unsigned a = 0; a < 3; a++) step[a] = (line.contact[a] - line.origin[a]) / (line.ContactFraction() * line.length);
	Check(Near(step[0], line.direction[0]) && Near(step[1], line.direction[1]) && Near(step[2], line.direction[2]),
		"ray contact recovers the same unit direction from origin, contact and fraction");
}

static void DecideTable()
{
	Check(Decide(false, true, false, false, false, true) == Route::Native, "off the main thread stays native");
	Check(Decide(true, false, false, false, false, true) == Route::Native, "a contact on anything but a hull stays native");
	Check(Decide(true, true, true, false, false, true) == Route::Pass, "a round from inside its own hull passes");
	Check(Decide(true, true, false, true, false, true) == Route::Hull, "a spent pick budget lands on the hull");
	Check(Decide(true, true, false, false, true, true) == Route::Hull, "a solid cab lands on the hull");
	Check(Decide(true, true, false, false, false, false) == Route::Hull, "an opening without a bone lands on the hull");
	Check(Decide(true, true, false, false, false, true) == Route::Occupant, "an opening onto a bone reaches the occupant");
	Check(Decide(true, true, false, false, true, false) == Route::Hull, "the probe's defaults land on the hull");
}

static void ShapeKeys()
{
	std::vector<std::uint8_t> hits;
	Collidable bone(kLayerBiped, 7);
	Hit(hits, 0.5f, &bone, {4, 9, 12});
	Hit(hits, 0.5f, &bone, {});
	Hit(hits, 0.5f, &bone, {3, kNoShapeKey, 8});
	Hit(hits, 0.5f, &bone, {1, 2, 3, 4, 5, 6, 7, 8});
	Check(LastShapeKey(hits.data()) == 12, "the last key before the first empty one");
	Check(LastShapeKey(hits.data() + kHitStride) == kNoShapeKey, "no keys gives the empty key");
	Check(LastShapeKey(hits.data() + 2 * kHitStride) == 3, "keys after an empty one are ignored");
	Check(LastShapeKey(hits.data() + 3 * kHitStride) == 8, "a full key path gives its last key");
}

static void BoneHits()
{
	Collidable hull(35, 1), driverFar(kLayerBiped, 7), driverNear(kLayerBiped, 7), driverBehind(kLayerBiped, 7),
		other(kLayerBiped, 9), clutter(2, 7);
	std::vector<std::uint8_t> hits;
	Hit(hits, 0.30f, &hull);
	Hit(hits, 0.20f, &driverBehind, {5});
	Hit(hits, 0.70f, &driverFar, {6});
	Hit(hits, 0.40f, &other, {7});
	Hit(hits, 0.45f, &clutter, {8});
	Hit(hits, 0.55f, &driverNear, {9});
	Hit(hits, 0.50f, nullptr);
	const std::int32_t count = (std::int32_t)(hits.size() / kHitStride);
	const std::uint8_t* hit = NearestBoneHit(hits.data(), count, 7, 0.30f, OwnerOf);
	Check(hit == hits.data() + 5 * kHitStride, "the nearest occupant bone past the contact");
	Check(hit && HitRoot(hit) == driverNear.bytes && Near(HitFraction(hit), 0.55f) && LastShapeKey(hit) == 9,
		"the chosen record carries its root, fraction and key");
	Check(NearestBoneHit(hits.data(), count, 9, 0.30f, OwnerOf) == hits.data() + 3 * kHitStride,
		"another actor's bones answer only for that actor");
	Check(!NearestBoneHit(hits.data(), count, 7, 0.80f, OwnerOf), "bones before the contact are ignored");
	Check(NearestBoneHit(hits.data(), count, 7, 0.10f, OwnerOf) == hits.data() + kHitStride,
		"an earlier bone counts once it is past the contact");
	Check(!NearestBoneHit(hits.data(), count, 1, 0.0f, OwnerOf), "a non-biped root is never a bone");
	Check(!NearestBoneHit(hits.data(), count, 0, 0.0f, OwnerOf) && !NearestBoneHit(nullptr, 3, 7, 0.0f, OwnerOf)
			&& !NearestBoneHit(hits.data(), 0, 7, 0.0f, OwnerOf),
		"no occupant, no data or no hits finds nothing");
	std::vector<std::uint8_t> nan;
	Hit(nan, NAN, &driverNear);
	Check(!NearestBoneHit(nan.data(), 1, 7, 0.0f, OwnerOf), "a non-finite fraction is never nearest");
}

static void OwnedContacts()
{
	Collidable hull(35, 1), other(35, 2), driver(kLayerBiped, 7);
	std::vector<std::uint8_t> hits;
	Hit(hits, 0.52f, &hull);
	Hit(hits, 0.30f, &hull);
	Hit(hits, 0.41f, &other);
	Hit(hits, 0.45f, &driver);
	Hit(hits, 0.38f, &hull);
	Hit(hits, 0.36f, nullptr);
	const std::int32_t count = (std::int32_t)(hits.size() / kHitStride);
	Check(Near(NearestOwnedFraction(hits.data(), count, 1, -1.0f, 0.0f, OwnerOf), 0.30f),
		"a compound hull's first contact is its nearest piece");
	Check(Near(NearestOwnedFraction(hits.data(), count, 1, 0.30f, 0.40f, OwnerOf), 0.38f),
		"past a contact the piece nearest a surface answers");
	Check(Near(NearestOwnedFraction(hits.data(), count, 1, 0.30f, 0.60f, OwnerOf), 0.52f),
		"a surface further on picks the further piece");
	Check(Near(NearestOwnedFraction(hits.data(), count, 2, -1.0f, 0.0f, OwnerOf), 0.41f),
		"another body's contact answers only for that body");
	Check(std::isinf(NearestOwnedFraction(hits.data(), count, 1, 0.52f, 0.60f, OwnerOf)),
		"no contact past the last one");
	Check(std::isinf(NearestOwnedFraction(hits.data(), count, 0, -1.0f, 0.0f, OwnerOf))
			&& std::isinf(NearestOwnedFraction(nullptr, 3, 1, -1.0f, 0.0f, OwnerOf))
			&& std::isinf(NearestOwnedFraction(hits.data(), 0, 1, -1.0f, 0.0f, OwnerOf)),
		"no owner, no data or no hits finds nothing");
	std::vector<std::uint8_t> nan;
	Hit(nan, NAN, &hull);
	Check(std::isinf(NearestOwnedFraction(nan.data(), 1, 1, -1.0f, 0.0f, OwnerOf)), "a non-finite fraction is never a contact");
}

int main()
{
	ShotLines();
	ContactProjection();
	DecideTable();
	ShapeKeys();
	BoneHits();
	OwnedContacts();
	std::printf("%s\n", failures ? "FAILED" : "ALL PASS");
	return failures ? 1 : 0;
}
