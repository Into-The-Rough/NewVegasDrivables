#pragma once

class NiNode;
class NiAVObject;
class NiGeometry;
class NiGeometryData;
struct NiVector3;

namespace Drivables
{
	//upright camera-facing quads cut from a baked atlas, rewritten every frame into one buffer
	//shape that the engine lights, fogs and draws in a single call
	class SpriteBatch
	{
	public:
		//cellStep is one cell's share of the sheet, zero when the cells tile it exactly
		struct Atlas { unsigned columns, rows; float cellWorld, pivotV, cellStep; };
		SpriteBatch(const char* path, const Atlas& atlas, unsigned quads);
		bool Prepare();
		bool Attach(NiNode* parent);
		void Begin();
		void Add(const NiVector3& position, unsigned cell, float scale);
		//a square lying on the ground, centred on position, size units across
		void AddGround(const NiVector3& position, unsigned cell, float size);
		void End();
		void Clear();
		unsigned Count() const { return m_used; }
		//the viewer's bearing around a figure facing heading, in turns from 0 (front) clockwise
		float ViewTurns(const NiVector3& position, float heading) const;

	private:
		bool Load();

		const char* m_path;
		Atlas m_atlas;
		unsigned m_quads;
		NiAVObject* m_template = nullptr;
		NiAVObject* m_node = nullptr;
		NiGeometry* m_shape = nullptr;
		NiGeometryData* m_data = nullptr;
		bool m_failed = false, m_held = false;
		unsigned m_used = 0;
		float m_camera[3] = {};
	};
}
