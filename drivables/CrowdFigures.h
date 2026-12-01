#pragma once

class NiNode;
struct NiVector3;

//skinned spectators for the band nearest the camera: one clone of the figure's nif per slot,
//its bones posed every frame from the baked tracks in crowd_tracks.bin, no actor
namespace Drivables::CrowdFigures
{
	enum Role : unsigned { Idle, Cheer, Run, Duck, Sit, Rise, SitDown, RoleCount };

	struct Play
	{
		Role role = Idle;
		float time = 0;
	};

	bool Prepare();
	bool Attach(NiNode* parent);
	unsigned FigureCount();
	bool HasRole(unsigned figure, Role role);
	//seconds in one pass of the role's clip
	float Duration(unsigned figure, Role role);
	int Acquire(unsigned figure);
	void Release(int slot);
	//blend runs from 0 (all from) to 1 (all to), loops wrap and one-shots hold their last frame
	void Pose(int slot, const NiVector3& position, float heading, float scale, const Play& from, const Play& to, float blend);
	void Finish();
	void Clear();
	unsigned Live();
}
