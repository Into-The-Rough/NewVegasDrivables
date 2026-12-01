#pragma once

#include "dynamics/GrassMask.h"

namespace CreosoteCrushPose
{
	//measured by tools/build_creosote_crush_tracks.py; old rusty retains its tested footprint
	inline constexpr GrassMask::Profile kTracks[] = {
		{0x000B10, "patrol_car", {-190, -96, -80}, {191, 88, 60}},
		{0x000B03, "highwayman", {-257, -90, -80}, {185, 92, 60}},
		{0x000AFB, "corvega", {-243, -101, -80}, {208, 101, 60}},
		{0x000AF3, "old_rusty_car", {-215, -82, -80}, {190, 82, 60}},
		{0x000ADF, "hotrod", {-116, -81, -80}, {142, 81, 60}},
		{0x000B17, "death_car", {-220, -104, -80}, {227, 104, 60}},
		{0x000ADB, "buggy", {-174, -89, -80}, {194, 89, 60}},
		{0x000AF8, "buggy_736", {-172, -80, -80}, {145, 80, 60}},
		{0x000BBB, "formula", {-151, -68, -80}, {138, 68, 60}},
		{0x000AFE, "truck_flatbed", {-385, -127, -80}, {302, 127, 60}},
		{0x000CF7, "truck_army", {-395, -127, -80}, {302, 127, 60}},
		{0x000CFC, "truck_fire", {-388, -127, -80}, {302, 127, 60}},
		{0x000B14, "golf_cart", {-132, -57, -80}, {118, 57, 60}},
		{0x000C66, "pershing", {-231, -129, -80}, {232, 126, 60}},
	};
}
