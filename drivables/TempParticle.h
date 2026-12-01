#pragma once
class TESObjectCELL;
class NiAVObject;
namespace Drivables::TempParticle
{
	struct Point { float x, y, z; };
	struct Matrix { float m[3][3]; };
	static_assert(sizeof(Point) == 12 && sizeof(Matrix) == 36, "native particle value arguments");
	//with a node to follow the effect keeps the place it was given against that node
	bool Spawn(TESObjectCELL* cell, const char* path, Matrix rotation, Point point, float lifetime, float scale,
		NiAVObject* follow = nullptr);
}
