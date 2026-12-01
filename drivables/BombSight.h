#pragma once

class TESObjectREFR;
struct NiVector3;
namespace Drivables { struct Config; namespace SceneQueries { struct Context; } }

//continuously computed impact point for a gravity drop: the round keeps the
//airframe's measured velocity, so the sight leads the aircraft
namespace Drivables::BombSight
{
	void Update(TESObjectREFR* vehicle, const Config& config, float dt, bool active,
		float groundHeight, const SceneQueries::Context& context);
	//launch state for a drop fired now, direction unit length, speed in game units/s
	void Release(TESObjectREFR* vehicle, NiVector3& origin, float* direction, float& speed);
	void NoteRelease(UInt32 projectileRefID);
	void Hide();
	void Reset();
}
