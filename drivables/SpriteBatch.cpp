#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "internal/netimmerse.h"
#include "SpriteBatch.h"
#include "SpriteBatchGeometry.h"
#include "Log.h"
#include <windows.h>
#include <cmath>
#include <initializer_list>

namespace Drivables
{
	//MarkAsChanged streams: 1 positions, 2 normals with binormals and tangents, 8 uvs
	constexpr UInt16 kDirtyStreams = 0x0B;
	constexpr float kBoundRadius = 16000.0f;
	//a ground quad floats this far above the spot so it never fights the land
	constexpr float kGroundLift = 1.5f;
	constexpr UInt32 kUnloadFile = 0x445300;
	constexpr UInt32 kClone = 0xA5D680, kUpdate = 0xA59C60;

	static void AddRef(NiRefObject* object) { InterlockedIncrement((volatile LONG*)&object->m_uiRefCount); }
	static void ReleaseRef(NiRefObject* object)
	{
		if (!InterlockedDecrement((volatile LONG*)&object->m_uiRefCount)) object->Free();
	}
	static void UpdateNode(NiAVObject* node)
	{
		NiUpdateData data = {};
		((void(__thiscall*)(NiAVObject*, NiUpdateData*))kUpdate)(node, &data);
	}
	//vtable 41 UpdateDownwardPass
	static void UpdateDownward(NiAVObject* node)
	{
		NiUpdateData data = {};
		(*(void(__thiscall**)(NiAVObject*, NiUpdateData*, UInt32))(*(UInt8**)node + 0xA4))(node, &data, 0);
	}
	static NiGeometry* FirstShape(NiAVObject* root)
	{
		NiNode* node = root ? root->GetNiNode() : nullptr;
		if (!node) return nullptr;
		for (UInt32 i = 0; i < node->m_children.Size(); i++) {
			NiAVObject* child = node->m_children.data[i];
			NiGeometry* geometry = child ? child->GetNiGeometry() : nullptr;
			if (geometry) return geometry;
		}
		return nullptr;
	}

	SpriteBatch::SpriteBatch(const char* path, const Atlas& atlas, unsigned quads)
		: m_path(path), m_atlas(atlas), m_quads(quads)
	{
	}

	bool SpriteBatch::Load()
	{
		auto loader = ModelLoader::GetSingleton();
		if (!loader) return false;
		m_template = loader->LoadModel(m_path, 0, true, false, false);
		//a model-cache hold can exist even when its scene node is null
		m_held = true;
		if (!m_template) {
			Log("sprite batch: %s failed to load", m_path);
			return false;
		}
		AddRef(m_template);
		m_node = ((NiAVObject*(__thiscall*)(NiAVObject*))kClone)(m_template);
		if (!m_node) return false;
		AddRef(m_node);
		NiGeometry* shape = FirstShape(m_node);
		NiGeometryData* data = shape ? shape->geometryData : nullptr;
		//the batch is rewritten in place, so it needs its cpu arrays, tangent space and no packed data
		if (!data || data->numVertices != m_quads * 4 || !data->vertices || !data->normals || !data->uvCoords
			|| !(data->dataFlags & 0xF000) || data->additionalData) {
			Log("sprite batch: %s is not a %u quad buffer (data %p verts %u flags %04X arrays %p %p %p extra %p)", m_path, m_quads,
				data, data ? data->numVertices : 0, data ? data->dataFlags : 0, data ? data->vertices : nullptr,
				data ? data->normals : nullptr, data ? data->uvCoords : nullptr, data ? data->additionalData : nullptr);
			return false;
		}
		if (!SpriteBatchGeometry::Create(shape, m_quads)) {
			Log("sprite batch: %s dynamic buffer creation failed", m_path);
			return false;
		}
		m_data = shape->geometryData;
		m_shape = shape;
		m_node->SetHidden(true);
		m_node->m_flags |= NiAVObject::kNiFlag_IgnoreFade;
		Log("sprite batch: %s %u quads loaded with native active counts, node flags %08X shape flags %08X data flags %04X",
			m_path, m_quads, m_node->m_flags, shape->m_flags, m_data->dataFlags);
		return true;
	}

	bool SpriteBatch::Prepare()
	{
		if (m_failed) return false;
		if (!m_data && !Load()) {
			m_failed = true;
			return false;
		}
		return true;
	}

	bool SpriteBatch::Attach(NiNode* parent)
	{
		if (!parent || !Prepare()) return false;
		if (m_node->m_parent != parent) {
			parent->AddObject(m_node, true);
			UpdateNode(m_node);
		}
		return true;
	}

	void SpriteBatch::Begin()
	{
		m_used = 0;
		UInt8* scene = *(UInt8**)0x11DEB7C;
		NiAVObject* camera = scene ? *(NiAVObject**)(scene + 0xAC) : nullptr;
		if (!camera) return;
		m_camera[0] = camera->m_transformWorld.translate.x;
		m_camera[1] = camera->m_transformWorld.translate.y;
		m_camera[2] = camera->m_transformWorld.translate.z;
	}

	float SpriteBatch::ViewTurns(const NiVector3& position, float heading) const
	{
		float turns = (atan2f(m_camera[0] - position.x, m_camera[1] - position.y) - heading) / 6.2831853f;
		return turns - floorf(turns);
	}

	void SpriteBatch::Add(const NiVector3& position, unsigned cell, float scale)
	{
		if (!m_data || m_used >= m_quads) return;
		float dx = m_camera[0] - position.x, dy = m_camera[1] - position.y;
		float length = sqrtf(dx * dx + dy * dy);
		if (length < 1.0f) return;
		float fx = dx / length, fy = dy / length;
		float us = m_atlas.cellStep > 0 ? m_atlas.cellStep : 1.0f / m_atlas.columns;
		float vs = m_atlas.cellStep > 0 ? m_atlas.cellStep : 1.0f / m_atlas.rows;
		float u0 = (float)(cell % m_atlas.columns) * us, v0 = (float)(cell / m_atlas.columns) * vs;
		float u1 = u0 + us, v1 = v0 + vs;

		float size = m_atlas.cellWorld * scale, half = size * 0.5f;
		float rx = -fy, ry = fx;
		float bottom = position.z - m_atlas.pivotV * size, top = bottom + size;
		unsigned base = m_used * 4, count = m_data->numVertices;
		NiVector3* v = m_data->vertices + base;
		v[0] = { position.x - rx * half, position.y - ry * half, bottom };
		v[1] = { position.x + rx * half, position.y + ry * half, bottom };
		v[2] = { position.x + rx * half, position.y + ry * half, top };
		v[3] = { position.x - rx * half, position.y - ry * half, top };
		NiPoint2* uv = m_data->uvCoords + base;
		uv[0] = { u0, v1 };
		uv[1] = { u1, v1 };
		uv[2] = { u1, v0 };
		uv[3] = { u0, v0 };
		//normals, then binormals at +count, then tangents at +2 count (packer semantics 3, 14, 13)
		NiVector3* normal = m_data->normals + base;
		NiVector3* binormal = normal + count;
		NiVector3* tangent = normal + 2 * count;
		for (unsigned i = 0; i < 4; i++) {
			normal[i] = { fx, fy, 0 };
			binormal[i] = { 0, 0, 1.0f };
			tangent[i] = { rx, ry, 0 };
		}
		m_used++;
	}

	void SpriteBatch::AddGround(const NiVector3& position, unsigned cell, float size)
	{
		if (!m_data || m_used >= m_quads || !(size > 0)) return;
		float us = m_atlas.cellStep > 0 ? m_atlas.cellStep : 1.0f / m_atlas.columns;
		float vs = m_atlas.cellStep > 0 ? m_atlas.cellStep : 1.0f / m_atlas.rows;
		float u0 = (float)(cell % m_atlas.columns) * us, v0 = (float)(cell / m_atlas.columns) * vs;
		float half = size * 0.5f, z = position.z + kGroundLift;
		unsigned base = m_used * 4, count = m_data->numVertices;
		NiVector3* v = m_data->vertices + base;
		v[0] = { position.x - half, position.y - half, z };
		v[1] = { position.x + half, position.y - half, z };
		v[2] = { position.x + half, position.y + half, z };
		v[3] = { position.x - half, position.y + half, z };
		NiPoint2* uv = m_data->uvCoords + base;
		uv[0] = { u0, v0 + vs };
		uv[1] = { u0 + us, v0 + vs };
		uv[2] = { u0 + us, v0 };
		uv[3] = { u0, v0 };
		NiVector3* normal = m_data->normals + base;
		NiVector3* binormal = normal + count;
		NiVector3* tangent = normal + 2 * count;
		for (unsigned i = 0; i < 4; i++) {
			normal[i] = { 0, 0, 1.0f };
			binormal[i] = { 0, 1.0f, 0 };
			tangent[i] = { 1.0f, 0, 0 };
		}
		m_used++;
	}

	void SpriteBatch::End()
	{
		if (!m_data) return;
		NiVector3 camera = { m_camera[0], m_camera[1], m_camera[2] };
		SpriteBatchGeometry::SetCount(m_data, m_used);
		m_node->SetHidden(m_used == 0);
		if (!m_used) return;
		m_data->bounds.center = camera;
		m_data->bounds.radius = kBoundRadius;
		m_data->MarkAsChanged(kDirtyStreams);
		UpdateDownward(m_node);
		//the world bounds are pinned on the camera whatever the selective update flags decided
		for (NiAVObject* object : { m_node, (NiAVObject*)m_shape }) {
			if (!object->m_kWorldBound) continue;
			object->m_kWorldBound->center = camera;
			object->m_kWorldBound->radius = kBoundRadius;
		}
	}

	void SpriteBatch::Clear()
	{
		if (m_node) {
			if (m_node->m_parent) m_node->m_parent->RemoveObject(m_node);
			ReleaseRef(m_node);
			m_node = nullptr;
		}
		if (m_template) {
			ReleaseRef(m_template);
			m_template = nullptr;
		}
		if (m_held) {
			m_held = false;
			if (auto loader = ModelLoader::GetSingleton())
				((void(__thiscall*)(void*, const char*, UInt8, int))kUnloadFile)(loader, m_path, 1, 1);
		}
		m_data = nullptr;
		m_shape = nullptr;
		m_failed = false;
		m_used = 0;
	}
}
