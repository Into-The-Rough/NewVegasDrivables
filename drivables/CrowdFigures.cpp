#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "internal/netimmerse.h"
#include "internal/utility.h"
#include "CrowdFigures.h"
#include "SceneApi.h"
#include "Log.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace Drivables::CrowdFigures
{
	//tools/bake_crowd_figures.py: figure_NN.nif with the Bip01 tree first, then crowd_tracks.bin
	constexpr unsigned kMaxFigures = 16, kMaxBones = 96, kMaxSlots = 256, kNewSlotsPerFrame = 8;
	constexpr unsigned short kNoClip = 0xFFFF;
	constexpr const char* kTracks = "Data\\meshes\\drivables\\crowd\\crowd_tracks.bin";
	constexpr UInt32 kUnloadFile = 0x445300;
	constexpr UInt32 kClone = 0xA5D680, kNiNew = 0xAA13E0, kNiNodeCtor = 0xA5ECB0, kUpdate = 0xA59C60;

	struct Key { float q[4], p[3]; };
	struct Track { unsigned bone; std::vector<Key> keys; };
	struct Clip { float fps = 30; unsigned frames = 0; bool loop = false; std::vector<Track> tracks; };
	struct Figure
	{
		NiAVObject* source = nullptr;
		bool held = false;
		unsigned short clips[RoleCount] = {};
		Key rest[kMaxBones] = {};
	};
	struct Slot
	{
		NiNode* node = nullptr;
		NiAVObject* bones[kMaxBones] = {};
		unsigned figure = 0;
		bool used = false;
	};

	static std::vector<NiFixedString> s_boneNames;
	static std::vector<Clip> s_clips;
	static Figure s_figures[kMaxFigures];
	static unsigned s_figureCount = 0, s_prepared = 0, s_newSlots = 0;
	static std::vector<Slot> s_slots;
	static NiNode* s_root = nullptr;
	static bool s_loaded = false, s_failed = false, s_tracksRead = false;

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
	//vtable 41 UpdateDownwardPass and vtable 63 UpdateUpwardPass
	static void UpdateDownward(NiAVObject* node)
	{
		NiUpdateData data = {};
		(*(void(__thiscall**)(NiAVObject*, NiUpdateData*, UInt32))(*(UInt8**)node + 0xA4))(node, &data, 0);
	}
	static void UpdateUpward(NiAVObject* node)
	{
		(*(void(__thiscall**)(NiAVObject*))(*(UInt8**)node + 0xFC))(node);
	}
	static void Path(char* path, size_t size, unsigned figure)
	{
		snprintf(path, size, "meshes\\drivables\\crowd\\figure_%02u.nif", figure);
	}

	static bool MapBones(NiAVObject* root, NiAVObject** out)
	{
		for (size_t b = 0; b < s_boneNames.size(); b++) {
			//niavobject vtable 0x9c matches interned names through the child tree
			out[b] = root->GetObjectByName(&s_boneNames[b]);
			if (!out[b]) return false;
		}
		return true;
	}

	//nif files store a rotation column by column, so memory holds the transpose of pyffi's rows
	//(MakeZRotation 0x4A0C90 writes cos, sin, 0, -sin, cos, 0, 0, 0, 1)
	static void ToMatrix(const float* q, NiMatrix33& m)
	{
		float w = q[0], x = q[1], y = q[2], z = q[3];
		m.cr[0][0] = 1 - 2 * (y * y + z * z); m.cr[1][0] = 2 * (x * y + z * w); m.cr[2][0] = 2 * (x * z - y * w);
		m.cr[0][1] = 2 * (x * y - z * w); m.cr[1][1] = 1 - 2 * (x * x + z * z); m.cr[2][1] = 2 * (y * z + x * w);
		m.cr[0][2] = 2 * (x * z + y * w); m.cr[1][2] = 2 * (y * z - x * w); m.cr[2][2] = 1 - 2 * (x * x + y * y);
	}
	static void FromMatrix(const NiMatrix33& m, float* q)
	{
		//inverse of ToMatrix, the same as quat_from_matrix in the bake
		float r00 = m.cr[0][0], r11 = m.cr[1][1], r22 = m.cr[2][2];
		float w = sqrtf(fmaxf(0.0f, 1 + r00 + r11 + r22)) * 0.5f;
		float x = sqrtf(fmaxf(0.0f, 1 + r00 - r11 - r22)) * 0.5f;
		float y = sqrtf(fmaxf(0.0f, 1 - r00 + r11 - r22)) * 0.5f;
		float z = sqrtf(fmaxf(0.0f, 1 - r00 - r11 + r22)) * 0.5f;
		x = copysignf(x, m.cr[2][1] - m.cr[1][2]);
		y = copysignf(y, m.cr[0][2] - m.cr[2][0]);
		z = copysignf(z, m.cr[1][0] - m.cr[0][1]);
		float n = sqrtf(w * w + x * x + y * y + z * z);
		if (n < 1e-6f) { q[0] = 1; q[1] = q[2] = q[3] = 0; return; }
		q[0] = w / n; q[1] = x / n; q[2] = y / n; q[3] = z / n;
	}
	static void Mix(const Key& a, const Key& b, float t, Key& out)
	{
		float d = a.q[0] * b.q[0] + a.q[1] * b.q[1] + a.q[2] * b.q[2] + a.q[3] * b.q[3];
		float s = d < 0 ? -1.0f : 1.0f, n = 0;
		for (int i = 0; i < 4; i++) { out.q[i] = a.q[i] + (s * b.q[i] - a.q[i]) * t; n += out.q[i] * out.q[i]; }
		n = n > 1e-12f ? 1.0f / sqrtf(n) : 1.0f;
		for (int i = 0; i < 4; i++) out.q[i] *= n;
		for (int i = 0; i < 3; i++) out.p[i] = a.p[i] + (b.p[i] - a.p[i]) * t;
	}

	static bool ReadTracks()
	{
		FILE* file = nullptr;
		fopen_s(&file, kTracks, "rb");
		if (!file) { Log("crowd figures: cannot open %s", kTracks); return false; }
		std::vector<unsigned char> raw;
		unsigned char chunk[65536];
		for (size_t got; (got = fread(chunk, 1, sizeof chunk, file)) > 0;) raw.insert(raw.end(), chunk, chunk + got);
		fclose(file);
		size_t at = 0;
		auto take = [&](void* out, size_t n) {
			if (at + n > raw.size()) return false;
			memcpy(out, raw.data() + at, n);
			at += n;
			return true;
		};
		char magic[4];
		UInt32 bones = 0, clips = 0;
		if (!take(magic, 4) || memcmp(magic, "DCT1", 4) || !take(&bones, 4) || !bones || bones > kMaxBones) return false;
		for (UInt32 b = 0; b < bones; b++) {
			unsigned char len = 0;
			char name[256] = {};
			if (!take(&len, 1) || !take(name, len)) return false;
			s_boneNames.push_back(NiFixedString::Intern(name));
		}
		if (!take(&clips, 4) || clips > 256) return false;
		s_clips.resize(clips);
		for (Clip& clip : s_clips) {
			unsigned char len = 0;
			char name[256];
			UInt32 frames = 0, loop = 0, tracks = 0;
			if (!take(&len, 1) || !take(name, len) || !take(&clip.fps, 4) || !take(&frames, 4) || !take(&loop, 4) || !take(&tracks, 4))
				return false;
			if (!std::isfinite(clip.fps) || clip.fps <= 0 || frames < 2 || frames > 4096 || tracks > bones) return false;
			clip.frames = frames;
			clip.loop = loop != 0;
			clip.tracks.resize(tracks);
			for (Track& track : clip.tracks) {
				unsigned short bone = 0;
				if (!take(&bone, 2) || bone >= bones) return false;
				track.bone = bone;
				track.keys.resize(frames);
				if (!take(track.keys.data(), frames * sizeof(Key))) return false;
			}
		}
		UInt32 figures = 0, roles = 0;
		if (!take(&figures, 4) || !take(&roles, 4) || !figures || figures > kMaxFigures || roles != RoleCount) return false;
		for (UInt32 f = 0; f < figures; f++) {
			if (!take(s_figures[f].clips, sizeof s_figures[f].clips)) return false;
			for (unsigned short clip : s_figures[f].clips)
				if (clip != kNoClip && clip >= clips) return false;
			//every figure stands and cheers
			if (s_figures[f].clips[Idle] == kNoClip || s_figures[f].clips[Cheer] == kNoClip) return false;
		}
		s_figureCount = figures;
		return at == raw.size();
	}

	static bool Load()
	{
		if (s_loaded || s_failed) return s_loaded;
		auto loader = ModelLoader::GetSingleton();
		if (!loader) return false;
		if (!s_tracksRead) {
			if (!ReadTracks()) {
				Log("crowd figures: %s unreadable", kTracks);
				s_failed = true;
			} else s_tracksRead = true;
			return false;
		}
		unsigned f = s_prepared;
		char path[96];
		Path(path, sizeof path, f);
		NiAVObject* root = loader->LoadModel(path, 0, true, false, false);
		//a model-cache hold can exist even when its scene node is null
		s_figures[f].held = true;
		if (root) AddRef(root);
		s_figures[f].source = root;
		NiAVObject* bones[kMaxBones];
		if (!root || !MapBones(root, bones)) {
			Log("crowd figures: %s unusable (root %p)", path, root);
			s_failed = true;
			return false;
		}
		for (size_t b = 0; b < s_boneNames.size(); b++) {
			FromMatrix(bones[b]->m_transformLocal.rotate, s_figures[f].rest[b].q);
			const NiVector3& t = bones[b]->m_transformLocal.translate;
			s_figures[f].rest[b].p[0] = t.x;
			s_figures[f].rest[b].p[1] = t.y;
			s_figures[f].rest[b].p[2] = t.z;
		}
		if (++s_prepared < s_figureCount) return false;
		s_loaded = true;
		Log("crowd figures: %u figures, %u bones, %u clips loaded", s_figureCount, (unsigned)s_boneNames.size(), (unsigned)s_clips.size());
		return true;
	}

	bool Prepare()
	{
		for (unsigned attempt = 0; attempt <= kMaxFigures && !s_loaded && !s_failed; ++attempt) Load();
		return s_loaded;
	}

	bool Attach(NiNode* parent)
	{
		s_newSlots = 0;
		if (!parent || !Load()) return false;
		if (!s_root) {
			void* memory = ((void*(__cdecl*)(UInt32))kNiNew)(0xAC);
			s_root = memory ? ((NiNode*(__thiscall*)(void*, int))kNiNodeCtor)(memory, 0) : nullptr;
			if (!s_root) return false;
			AddRef(s_root);
		}
		if (s_root->m_parent != parent) {
			parent->AddObject(s_root, true);
			UpdateNode(s_root);
		}
		return true;
	}

	unsigned FigureCount() { return s_loaded ? s_figureCount : 0; }

	bool HasRole(unsigned figure, Role role)
	{
		return s_loaded && figure < s_figureCount && role < RoleCount && s_figures[figure].clips[role] != kNoClip;
	}

	float Duration(unsigned figure, Role role)
	{
		if (!HasRole(figure, role)) return 0;
		const Clip& clip = s_clips[s_figures[figure].clips[role]];
		return (clip.loop ? clip.frames : clip.frames - 1) / clip.fps;
	}

	int Acquire(unsigned figure)
	{
		if (!s_loaded || !s_root || figure >= s_figureCount) return -1;
		for (size_t i = 0; i < s_slots.size(); i++) {
			Slot& slot = s_slots[i];
			if (slot.used || slot.figure != figure) continue;
			slot.used = true;
			slot.node->m_flags &= ~NiAVObject::kNiFlag_Hidden;
			return (int)i;
		}
		if (s_slots.size() >= kMaxSlots || s_newSlots >= kNewSlotsPerFrame) return -1;
		++s_newSlots;
		NiAVObject* clone = ((NiAVObject*(__thiscall*)(NiAVObject*))kClone)(s_figures[figure].source);
		NiNode* node = clone ? clone->GetNiNode() : nullptr;
		if (!node) {
			if (clone) { AddRef(clone); ReleaseRef(clone); }
			return -1;
		}
		AddRef(node);
		Slot slot;
		slot.node = node;
		slot.figure = figure;
		if (!MapBones(node, slot.bones)) {
			ReleaseRef(node);
			return -1;
		}
		slot.used = true;
		node->m_flags |= NiAVObject::kNiFlag_IgnoreFade;
		s_root->AddObject(node, true);
		s_slots.push_back(slot);
		return (int)s_slots.size() - 1;
	}

	void Release(int index)
	{
		if (index < 0 || (size_t)index >= s_slots.size()) return;
		Slot& slot = s_slots[index];
		slot.used = false;
		slot.node->m_flags |= NiAVObject::kNiFlag_Hidden;
	}

	//the figure's rest pose with the clip's keyed bones laid over it
	static void Sample(const Figure& figure, const Play& play, Key* out)
	{
		memcpy(out, figure.rest, sizeof(Key) * s_boneNames.size());
		unsigned short index = play.role < RoleCount ? figure.clips[play.role] : kNoClip;
		if (index == kNoClip) return;
		const Clip& clip = s_clips[index];
		float frame = (std::isfinite(play.time) ? play.time : 0) * clip.fps;
		unsigned a, b;
		float t;
		if (clip.loop) {
			frame = fmodf(frame, (float)clip.frames);
			if (frame < 0) frame += clip.frames;
			a = (unsigned)frame % clip.frames;
			b = (a + 1) % clip.frames;
			t = frame - floorf(frame);
		}
		else {
			float last = (float)(clip.frames - 1);
			frame = frame < 0 ? 0 : frame > last ? last : frame;
			a = (unsigned)frame;
			b = a + 1 < clip.frames ? a + 1 : a;
			t = frame - a;
		}
		for (const Track& track : clip.tracks) Mix(track.keys[a], track.keys[b], t, out[track.bone]);
	}

	void Pose(int index, const NiVector3& position, float heading, float scale, const Play& from, const Play& to, float blend)
	{
		if (index < 0 || (size_t)index >= s_slots.size()) return;
		Slot& slot = s_slots[index];
		const Figure& figure = s_figures[slot.figure];
		Key a[kMaxBones], b[kMaxBones];
		Sample(figure, to, a);
		bool mixing = std::isfinite(blend) && blend < 0.999f;
		if (mixing) Sample(figure, from, b);
		float w = mixing ? (blend > 0 ? blend : 0) : 1;
		for (size_t i = 0; i < s_boneNames.size(); i++) {
			Key k;
			if (mixing) Mix(b[i], a[i], w, k);
			else k = a[i];
			NiTransform& local = slot.bones[i]->m_transformLocal;
			ToMatrix(k.q, local.rotate);
			local.translate.x = k.p[0]; local.translate.y = k.p[1]; local.translate.z = k.p[2];
		}
		slot.node->m_transformLocal.translate = position;
		slot.node->m_transformLocal.scale = scale;
		((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(&slot.node->m_transformLocal.rotate, heading);
		UpdateDownward(slot.node);
	}

	void Finish()
	{
		if (s_root) UpdateUpward(s_root);
	}

	unsigned Live()
	{
		unsigned live = 0;
		for (const Slot& slot : s_slots) live += slot.used;
		return live;
	}

	void Clear()
	{
		for (Slot& slot : s_slots) {
			if (s_root) s_root->RemoveObject(slot.node);
			ReleaseRef(slot.node);
		}
		s_slots.clear();
		if (s_root) {
			if (s_root->m_parent) s_root->m_parent->RemoveObject(s_root);
			ReleaseRef(s_root);
			s_root = nullptr;
		}
		auto loader = ModelLoader::GetSingleton();
		for (unsigned f = 0; f < kMaxFigures; f++) {
			if (s_figures[f].source) ReleaseRef(s_figures[f].source);
			s_figures[f].source = nullptr;
			if (loader && s_figures[f].held) {
				char path[96];
				Path(path, sizeof path, f);
				((void(__thiscall*)(void*, const char*, UInt8, int))kUnloadFile)(loader, path, 1, 1);
			}
			s_figures[f].held = false;
		}
		s_boneNames.clear();
		s_clips.clear();
		s_figureCount = s_prepared = s_newSlots = 0;
		s_tracksRead = false;
		s_loaded = false;
		s_failed = false;
	}
}
