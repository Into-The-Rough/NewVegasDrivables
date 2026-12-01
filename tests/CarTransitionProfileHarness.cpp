#include "../drivables/CarAnim.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static unsigned failures;
static void Check(bool ok, const char* message)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", message);
	if (!ok) ++failures;
}

int main(int argc, char** argv)
{
	using namespace CarTransitionProfile;
	if (argc == 2 && !std::strcmp(argv[1], "--profiles")) {
		for (const auto& p : kProfiles)
			std::printf("%s\t%s\t%s\t%s\t%.3f\t%.3f\t%.3f\n", p.name, p.folder,
				p.sequences[0], p.sequences[1], p.standingForward, p.standingSide, p.standingHeight);
		return 0;
	}
	Check(Find(0x00000AF8) == kType736, "736 keeps its transition profile");
	for (unsigned char missing = 0; missing <= Drivables::DoorDamage::kBoth; ++missing)
		Check(!DriverClipAvailable(0xAF8, missing), "doorless 736 skips door-handling entry and exit");
	Check(Find(0x00000B03) == kHighwayman, "Highwayman has a separate transition profile");
	Check(Find(0x24BA75) == kHighwayman && !Supported(0x0124BA75), "Supercharged Highwayman shares transitions without accepting full form IDs");
	Check(DriverClipAvailable(0x24BA75, Drivables::DoorDamage::kRight)
			&& !DriverClipAvailable(0x24BA75, Drivables::DoorDamage::kLeft),
		"Supercharged Highwayman uses the original driver door");
	Check(kType736 == 0 && kHighwayman == 1, "proven profiles keep their cache indices");
	Check(kCount == 9, "imported cars have dedicated transition profiles");
	Check(Find(0xC8A) == kInterceptor && Find(0xC8C) == kDeSoto,
		"imported cars select their own fitted pairs");
	Check(DriverClipAvailable(0xC8A, Drivables::DoorDamage::kLeft)
		&& !DriverClipAvailable(0xC8A, Drivables::DoorDamage::kRight),
		"Interceptor entry depends on the right driver door");
	Check(DriverClipAvailable(0xC8C, Drivables::DoorDamage::kRight)
		&& !DriverClipAvailable(0xC8C, Drivables::DoorDamage::kLeft),
		"DeSoto entry depends on the left driver door");
	Check(!DriverClipAvailable(0, 0), "unknown profiles cannot enter through a guessed driver door");
	Check(Find(0xADF) == kHotrod, "Hotrod selects its fitted transition pair");
	Check(Find(0xAF3) == kOldRustyCar, "Old Rusty Car selects its fitted transition pair");
	Check(Find(0xB10) == kPatrolCar, "Patrol Car selects its fitted transition pair");
	Check(Find(0xB17) == kDeathCar, "Death Car selects its fitted transition pair");
	Check(Find(0xADB) == kInvalid && !Supported(0xADB),
		"doorless Apocalyptic Buggy cannot select door-handling entry or exit");
	Check(Find(0xAFB) == kCorvega, "Corvega selects its own lowered-seat pair");
	Check(!std::strcmp(kProfiles[kCorvega].folder, "corvega\\"),
		"Corvega loads its fitted cabin transitions");
	Check(!Supported(0xAFE), "flatbed keeps quick entry and exit");
	Check(!Supported(0) && !Supported(0xFF000AF8), "invalid or unmasked IDs cannot select a profile");
	const auto& old = kProfiles[kType736];
	Check(!std::strcmp(old.sequences[0], "SpecialIdle_DrvCar_Car_GetIn_Driver")
		&& !std::strcmp(old.sequences[1], "SpecialIdle_DrvCar_Car_GetOut_Driver")
		&& !std::strcmp(old.folder, "buggy_736\\"), "736 loads its own fitted transition folder");
	Check(std::fabs(old.standingForward + 8.1f) < 0.0001f
		&& std::fabs(old.standingSide - 68.6f) < 0.0001f
		&& old.standingHeight == 20.0f, "736 standing calibration stays unchanged");
	const auto& highwayman = kProfiles[kHighwayman];
	Check(!std::strcmp(highwayman.folder, "highwayman\\"), "Highwayman loads its own folder");
	Check(std::strcmp(old.sequences[0], highwayman.sequences[0])
		&& std::strcmp(old.sequences[1], highwayman.sequences[1])
		&& std::strcmp(highwayman.sequences[0], highwayman.sequences[1]),
		"cached sequences cannot cross-match another car or direction");
	Check(std::fabs(highwayman.standingForward + 8.1f) < 0.0001f
		&& std::fabs(highwayman.standingSide - 68.6f) < 0.0001f
		&& highwayman.standingHeight == 20.0f, "Highwayman standing calibration stays unchanged");
	bool unique = true, fits = true, roundTrip = true;
	for (unsigned i = 0; i < kCount; ++i) {
		const auto& p = kProfiles[i];
		roundTrip &= Find(p.baseLow) == i && Supported(p.baseLow);
		for (unsigned direction = 0; direction < 2; ++direction) {
			fits &= std::strlen(p.folder) + std::strlen(p.sequences[direction]) + 80 < 512;
			for (unsigned j = 0; j < kCount; ++j)
				for (unsigned other = 0; other < 2; ++other)
					if (i != j || direction != other)
						unique &= std::strcmp(p.sequences[direction], kProfiles[j].sequences[other]) != 0;
		}
	}
	Check(roundTrip, "every enabled car resolves its own cache slot");
	Check(unique, "all transition sequence names stay distinct");
	Check(fits, "transition model paths fit the runtime path buffer");
	CarAnim::Rider rider;
	Check(rider.transitionProfile == kInvalid && !rider.active && !rider.transition,
		"an unmounted or AI rider does not implicitly select 736");
	rider.transitionProfile = kHighwayman;
	rider = CarAnim::Rider();
	Check(rider.transitionProfile == kInvalid, "ride reset discards the old profile");
	return failures ? 1 : 0;
}
