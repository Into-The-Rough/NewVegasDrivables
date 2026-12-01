#include "nvse/GameAPI.h"
#include "internal/netimmerse.h"
#include "SpriteBatchGeometry.h"
#include <cstdint>
#include <cstring>
#include <limits>

namespace Drivables::SpriteBatchGeometry {
	class DynamicData : public NiTriShapeData {
	public:
		uint16_t activeVertices;
		uint16_t activeTriangles;
	};

	static_assert(sizeof(DynamicData) == 0x5C);
	static_assert(offsetof(DynamicData, activeVertices) == 0x58);
	static_assert(offsetof(DynamicData, activeTriangles) == 0x5A);

	template<class T> static T* Copy(const T* source, unsigned count)
	{
		if (!source) return nullptr;
		auto copy = Ni_Alloc<T>(count);
		if (copy) std::memcpy(copy, source, count * sizeof(T));
		return copy;
	}

	bool Create(NiGeometry* shape, unsigned quads)
	{
		constexpr unsigned kMaxQuads = (std::numeric_limits<uint16_t>::max)() / 4;
		constexpr unsigned kStreamFlags = 0x3FFF;
		if (!shape || shape->skinInstance || shape->m_controller || !shape->geometryData || !quads || quads > kMaxQuads) return false;
		auto source = shape->geometryData->GetShapeData();
		if (!source || source->numVertices != quads * 4 || source->numTriangles != quads * 2
			|| source->trianglePoints != quads * 6 || !source->triangles || !source->vertices
			|| !source->normals || !source->uvCoords || source->additionalData
			|| (source->dataFlags & kStreamFlags) != (NiGeometryData::eData_NBT | NiGeometryData::eData_UVSet)) return false;
		auto indices = reinterpret_cast<const uint16_t*>(source->triangles);
		for (unsigned i = 0; i < quads * 6; ++i)
			if (indices[i] / 4 != i / 6) return false;
		auto vertices = Copy(source->vertices, quads * 4);
		auto normals = Copy(source->normals, quads * 12);
		auto colors = Copy(source->vertexColors, quads * 4);
		auto uv = Copy(source->uvCoords, quads * 4);
		auto triangles = Copy(source->triangles, quads * 2);
		auto data = Ni_Alloc<DynamicData>();
		if (!vertices || !normals || !uv || !triangles || !data || (source->vertexColors && !colors)) {
			Ni_Free(vertices, quads * 4);
			Ni_Free(normals, quads * 12);
			Ni_Free(colors, quads * 4);
			Ni_Free(uv, quads * 4);
			Ni_Free(triangles, quads * 2);
			Ni_Free(data);
			return false;
		}
		//native ctor owns the arrays, capacity remains the tangent/binormal stride
		ThisCall<DynamicData*>(0xA816A0, data, quads * 4, vertices, normals, colors, uv,
			1u, uint32_t(NiGeometryData::eData_NBT), quads * 2, triangles, quads * 4, quads * 2);
		data->keepFlags = NiGeometryData::eKeep_All;
		data->compressFlags = source->compressFlags;
		data->SetConsistency(NiGeometryData::eConsistency_Mutable);
		SetCount(data, 0);
		shape->SetGeometryData(data);
		return true;
	}

	void SetCount(NiGeometryData* data, unsigned quads)
	{
		data->SetVertexCount(static_cast<uint16_t>(quads * 4));
		//dynamic data's native 0xa4 slot sets active triangles, leaving capacity intact
		static_cast<NiTriShapeData*>(data)->Unk_29(quads * 2);
	}
}
