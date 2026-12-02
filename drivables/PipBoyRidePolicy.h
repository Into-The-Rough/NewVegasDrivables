#pragma once

#include <cctype>

namespace Drivables::PipBoyRidePolicy {
	inline bool CameraAligned(const float (&camera)[3][3], const float (&marker)[3][3])
	{
		//the camera's forward and up are the Camera1st marker's y and z axes
		constexpr float kCosTwoDegrees = 0.99939083f;
		const float forward = camera[0][0] * marker[0][1] + camera[1][0] * marker[1][1] + camera[2][0] * marker[2][1];
		const float up = camera[0][1] * marker[0][2] + camera[1][1] * marker[1][2] + camera[2][1] * marker[2][2];
		return forward >= kCosTwoDegrees && up >= kCosTwoDegrees;
	}

	//the engine names a group clip by its path under meshes, the player's own first-person set sits in this folder
	constexpr char kOwnClipFolder[] = "Characters\\_1stPerson\\";

	inline bool OwnArmClip(const char* name)
	{
		if (!name) return false;
		for (const char* own = kOwnClipFolder; *own; ++own, ++name)
			if (std::tolower((unsigned char)*name) != std::tolower((unsigned char)*own)) return false;
		return true;
	}
}
