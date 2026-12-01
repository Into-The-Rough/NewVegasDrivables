#pragma once

namespace Drivables::WildHorses
{
	inline constexpr unsigned kWorld = 0xDA726, kPreviousRef = 0xCF3;
	inline constexpr unsigned kAnchors[] = {0xCF0, 0xCF1, 0xCF2, 0xE0A, 0xE0B};
	inline constexpr unsigned kCoats[] = {0xC2C, 0xC2D, 0xC2E, 0xC2F, 0xC30, 0xC31, 0xCEE, 0xCEF, 0xCCF};
	//a herd's horses in slot order, living herds, then Camp Searchlight and the Old Nuclear Test Site, then the fixed white horse
	struct Site { float x, y, z; };
	inline constexpr Site kSites[] = {
		{-60319, -36724, 6026.69f}, {-60469, -37024, 6030.82f},
		{-60019, -36874, 6005.57f}, {-60619, -36574, 6064.11f},
		{43442, -7335, 5239.64f}, {43592, -7635, 5218.35f},
		{43592, -7035, 5263.63f}, {43142, -7485, 5283.43f},
		{-86236, 92543, 10187.65f}, {-85636, 92243, 10175.8f},
		{-85936, 92693, 10221.98f}, {-85786, 91793, 10166.32f},
		{33025, -100183, 6783.96f}, {33025, -100483, 6783.75f},
		{-7949.3f, -117782.6f, 9864}, {-7758.7f, -117980.1f, 9867.72f},
		{-86236, 91643, 10269.37f}};
}
