"""The WORLD tab's presets: each one is recognised once applied, a single changed switch makes the content custom."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
fixture = r"""
#include <cassert>
#include <cstdio>
#include <cstring>
#include "drivables/WorldPresetPolicy.h"

using namespace WorldPresetPolicy;

//the shipped lists: two horse carts, forty vehicles to find, four fuel and coolant switches
static Content Shipped()
{
	Content content;
	content.carts = content.cartsOn = 2;
	content.findsOf = content.findsOn = 40;
	content.fuelOf = content.fuelOn = 4;
	return content;
}

int main()
{
	//the mod as shipped is everything
	static_assert(kPresetCount == 2);
	Content shipped = Shipped();
	assert(Current(shipped) == 0 && !strcmp(kPresets[0].name, "EVERYTHING"));

	//every preset is recognised once applied, from any of the others, and applying it twice changes nothing
	for (unsigned from = 0; from < kPresetCount; ++from)
		for (unsigned to = 0; to < kPresetCount; ++to) {
			Content content = Applied(Applied(shipped, kPresets[from]), kPresets[to]);
			assert(Current(content) == to);
			Content again = Applied(content, kPresets[to]);
			assert(Current(again) == to && again.findsOn == content.findsOn && again.rides == content.rides);
		}

	//horses only: wild horses, carts and feed, nobody on the roads, no hostile encounters, vehicles, fuel or deliveries
	Content horses = Applied(shipped, kPresets[1]);
	assert(!strcmp(kPresets[1].name, "MOUNTS ONLY"));
	assert(horses.traffic == kTrafficOff && !horses.journeys && !horses.travellers);
	assert(horses.mountsOnly && horses.wildHorses && horses.cartsOn == 2 && !horses.finds && !horses.sites && horses.feed);
	assert(horses.hostile == kHostileNone && horses.fuelOn == 0 && !horses.deliveries);
	//the single vehicle choices are left as they were for the day the master comes back on
	assert(horses.findsOn == 40);
	//with the roads empty the rides choice does not tell presets apart
	for (unsigned rides = 0; rides < kRidesCount; ++rides) {
		Content any = horses;
		any.rides = rides;
		assert(Current(any) == 1);
	}

	//the content the removed garage only preset left behind is custom
	Content garage = horses;
	garage.wildHorses = garage.feed = false;
	garage.cartsOn = 0;
	garage.fuelOn = 4;
	garage.deliveries = true;
	assert(Current(garage) == kCustom);

	//one changed switch is custom, for each preset
	for (unsigned i = 0; i < kPresetCount; ++i) {
		Content base = Applied(shipped, kPresets[i]);
		Content changed = base;
		changed.mountsOnly = !changed.mountsOnly;
		assert(Current(changed) == kCustom);
		changed = base;
		changed.wildHorses = !changed.wildHorses;
		assert(Current(changed) == kCustom);
		changed = base;
		changed.traffic = base.traffic == kTrafficBusy ? kTrafficNormal : kTrafficBusy;
		assert(Current(changed) == kCustom);
		changed = base;
		changed.hostile = kHostileOther;
		assert(Current(changed) == kCustom);
		changed = base;
		changed.cartsOn = 1;
		assert(Current(changed) == kCustom);
		changed = base;
		changed.fuelOn = 1;
		assert(Current(changed) == kCustom);
		changed = base;
		changed.deliveries = !changed.deliveries;
		assert(Current(changed) == kCustom);
	}

	//everything means every vehicle: one place switched off is custom, under horses only it is not looked at
	Content one = shipped;
	one.findsOn = 39;
	assert(Current(one) == kCustom);
	Content horsesOne = horses;
	horsesOne.findsOn = 12;
	assert(Current(horsesOne) == 1);

	//horse traffic on the roads is not a preset
	Content riders = horses;
	riders.traffic = kTrafficQuiet;
	riders.rides = kRidesHorses;
	assert(Current(riders) == kCustom);

	std::printf("world presets: everything and horses only are each recognised once applied, any single change is custom\n");
}
"""

page = (root / "drivables" / "WorldPage.cpp").read_text(encoding="utf-8")
menu = (root / "drivables" / "ConfigMenu.cpp").read_text(encoding="utf-8")
#the page finds its switches by ini key, each one must be a row of the menu's table
for key in ("bWildHorses", "bWorldPlacements", "bWorldMountsOnly", "bWorldSites", "bWorldVehicleSpawning", "bHorseFeedDrops", "bVendorJerryCans",
            "bVendorCoolant", "bCoolantLoot", "bJerrycanLoot"):
    assert f'"{key}"' in page, key
    assert f'"{key}")' in menu, key
#the tab is in the menu, GARAGE and RACING stay tabs whatever the preset, and the page it replaced is not a tab of its own
assert '"GARAGE", "WORLD", "SETTINGS", "CONTROLS", "MOUNTS", "RACING"' in menu
assert "kSectionTravellers" not in menu

with TemporaryDirectory() as directory:
    source = Path(directory) / "world_preset.cpp"
    exe = Path(directory) / "world_preset"
    source.write_text(fixture)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined", "-I", str(root), str(source), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
