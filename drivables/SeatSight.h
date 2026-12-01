#pragma once
#include "drivables/SeatFirePolicy.h"

class TESObjectREFR;
struct NiVector3;

//what a seat sees of its own ride on a line out of it, read from the ride's shown mesh rather than a table
namespace Drivables::SeatSight {
	//names are copied, a survey outlives the mesh it read
	struct Seen {
		SeatFirePolicy::Shell shell;
		char solidName[48] = {};
		char paneName[48] = {};
	};

	//one triangle pick along a unit direction from the eye, false once this frame's picks are spent
	bool Survey(TESObjectREFR* vehicle, const NiVector3& eye, const NiVector3& direction, Seen& out);
	//the model, glass and doors a survey stands for
	UInt64 ShellKey(TESObjectREFR* vehicle);
	void Reset();
}
