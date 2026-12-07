#include "../drivables/SealedCabPolicy.h"

#include <cmath>
#include <cstdio>

using namespace Drivables::SealedCab;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	Registry registry;
	Check(registry.Seal(0x100, 0x200), "a driver seals into a vehicle");
	Check(registry.VehicleFor(0x100) == 0x200, "the sealed driver maps to its vehicle");
	Check(registry.Seal(0x100, 0x200), "sealing again is idempotent");
	Check(!registry.Seal(0, 0x200) && !registry.Seal(0x100, 0) && !registry.Seal(0x300, 0x300),
		"empty or self pairs are refused");
	Check(registry.Seal(0x100, 0x201) && registry.VehicleFor(0x100) == 0x201,
		"a driver moving vehicles keeps one entry");
	Check(registry.Seal(0x101, 0x201) && registry.VehicleFor(0x100) == 0,
		"a vehicle holds one sealed driver");
	registry.Unseal(0x101);
	Check(registry.VehicleFor(0x101) == 0 && registry.Slot(0x101) == Registry::kSlots,
		"unsealing clears the driver");

	registry.Reset();
	bool all = true;
	for (unsigned i = 0; i < Registry::kSlots; ++i) all &= registry.Seal(0x1000 + i, 0x2000 + i);
	Check(all, "every slot seals an ai driver at once");
	Check(!registry.Seal(0x1FFF, 0x2FFF), "one more is refused");
	Check(registry.VehicleFor(0x1000 + 7) == 0x2000 + 7, "every slot keeps its pair");
	registry.Unseal(0x1000 + 3);
	Check(registry.Seal(0x1FFF, 0x2FFF), "a freed slot is reused");

	Check(RouteHit(false, true, false) == HitRoute::Native, "unsealed hits are native");
	Check(RouteHit(true, false, false) == HitRoute::Native,
		"off-thread hits pass through and return on the main thread replay");
	Check(RouteHit(true, true, false) == HitRoute::Hull, "a sealed driver's hit lands on the hull");
	Check(RouteHit(true, true, true) == HitRoute::Drop, "explosions already damage the hull on their own");

	Check(RouteHit(true, true, false, true) == HitRoute::Native, "an admitted shot hits the driver natively");
	Check(!ShieldsHitMagic(false, true, false), "unsealed hit magic runs natively");
	Check(!ShieldsHitMagic(true, false, false), "off-thread hit magic passes through");
	Check(ShieldsHitMagic(true, true, false), "non-admitted melee venom, poison and hull shots block hit magic");
	Check(!ShieldsHitMagic(true, true, true), "an admitted shot through an opening still applies hit magic");
	Check(registry.DriverFor(0x2000 + 7) == 0x1000 + 7 && registry.DriverFor(0x9999) == 0,
		"a vehicle maps back to its sealed driver");

	Registry crew;
	Check(crew.Seal(0x300, 0x400, false) && crew.Seal(0x301, 0x400, false) && crew.Seal(0x302, 0x400, false),
		"a closed cab seals every passenger it seats");
	Check(crew.VehicleFor(0x300) == 0x400 && crew.VehicleFor(0x301) == 0x400 && crew.VehicleFor(0x302) == 0x400,
		"a shared cab keeps each passenger's entry");
	Check(crew.Seal(0x301, 0x401, false) && crew.VehicleFor(0x301) == 0x401 && crew.VehicleFor(0x300) == 0x400,
		"a passenger moving rides keeps one entry and leaves the rest");
	crew.Unseal(0x300);
	Check(crew.VehicleFor(0x300) == 0 && crew.VehicleFor(0x302) == 0x400, "unsealing one passenger leaves its crewmates");
	Check(crew.Seal(0x303, 0x400) && crew.VehicleFor(0x302) == 0, "a sole occupant still displaces the vehicle's others");

	Check(CabOpen(1e30f, 80), "an empty door frame or a broken pane opens to the occupant's bones");
	Check(!CabOpen(40, 80), "a panel, pane or dashboard before the bones takes the round");
	Check(!CabOpen(1e30f, INFINITY), "a ray that misses the occupant's bones stays a hull hit");
	Check(CabOpen(80, 80), "the bone hit itself is not a blocker");
	Check(PassesContact(50, 80) && !PassesContact(120, 80), "the far side of the cab stops a miss");

	Check(EntersOpening(400, 396) && EntersOpening(400, 400 + Drivables::BonnetDamage::kShellReach),
		"a lost pane at the hull's first contact is the way in");
	Check(!EntersOpening(400, INFINITY) && !EntersOpening(400, 1e30f), "no lost pane on the ray is no way in");
	Check(!EntersOpening(400, 400 + Drivables::BonnetDamage::kShellReach + 1) && !EntersOpening(400, 250),
		"a lost pane on the far side is not where the round came in");
	Check(OpeningPasses(400, INFINITY, INFINITY) && OpeningPasses(400, 1e30f, 520),
		"nothing shown ahead lets the round fly on");
	Check(OpeningPasses(400, 470, 462) && !OpeningPasses(462, 470, INFINITY),
		"a seat or floor stops it at the hull contact nearest that surface");
	Check(!OpeningPasses(400, 402, INFINITY) && !OpeningPasses(400, 402, 520),
		"the frame beside the opening stops it where it struck");
	Check(!OpeningPasses(400, 470, 600), "a later contact further from the surface does not carry it on");

	Admissions admissions;
	Admission shot;
	shot.projectile = 0x1234;
	shot.projectileID = 0xFF000001;
	shot.driver = 0x100;
	shot.expires = 1000 + kAdmissionLifeMs;
	Check(admissions.Add(shot, 1000), "an admission is recorded");
	Check(admissions.Find(0x1234, 0xFF000001, 1500) != nullptr, "the same projectile finds its admission");
	Check(admissions.Find(0x1234, 0xFF000002, 1500) == nullptr, "a recycled pointer with a new id does not");
	Check(admissions.Find(0x1234, 0xFF000001, 1000 + kAdmissionLifeMs) == nullptr, "an admission expires");
	admissions.Spend(admissions.Find(0x1234, 0xFF000001, 1500));
	Check(admissions.Find(0x1234, 0xFF000001, 1500) == nullptr, "a spent admission is gone");
	float point[3] = {3, 4, 0};
	shot.direction[0] = 1;
	Check(shot.Distance(point) == 3, "distance runs along the shot line");

	Check(OpensCombatGate(true, false), "melee on a sealed driver reaches combathit");
	Check(!OpensCombatGate(true, true), "projectiles on a sealed driver stay ghosted");
	Check(!OpensCombatGate(false, false), "other ghosts stay ghosted");

	std::printf("%s\n", failures ? "FAILED" : "PASS sealed cab policy");
	return failures ? 1 : 0;
}
