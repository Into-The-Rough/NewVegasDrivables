#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Showroom.h"
#include "drivables/ShowroomLoading.h"
#include "drivables/ConfigMenuRenderer.h"
#include "drivables/Log.h"
#include "third_party/imgui/imgui.h"
#include "LiveryParts.h"
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::Showroom
{
	using ShowroomLoading::View;

	constexpr float kRadius = 100.0f;
	//parked far above the player, the menu scene node is its own graph but the fade and light radius are distance based
	constexpr float kAltitude = 30000.0f;
	constexpr float kSpinRate = 0.35f, kPitch = 0.2f, kHalfTanV = 0.2f;
	constexpr float kNear = 10.0f, kFar = 5000.0f;
	constexpr float kTurnHold = 2.5f, kZoomStep = 0.9f, kZoomNear = 0.55f, kZoomFar = 1.6f;

	constexpr UInt32 kLookupForm = 0x4839C0, kDynamicCast = 0xEC43FB;
	constexpr UInt32 kRttiForm = 0x1183028, kRttiModel = 0x11831E8;
	constexpr UInt32 kNiNew = 0xAA13E0, kNiNodeCtor = 0xA5ECB0;
	constexpr UInt32 kGetBlockByName = 0x4AAE30, kGetShadowSceneNode = 0x450B80;
	constexpr UInt32 kAddAllLightsFromNode = 0xB5CA70, kRemoveAllSceneLights = 0xB5D180;
	constexpr UInt32 kClearChildren = 0x572160, kUpdate = 0xA59C60;
	constexpr UInt32 kRenderer = 0x11F4748, kClearBuffer = 0x7148C0;
	//the late frame hook runs after the frame's target group ended, camera data and clears refuse outside one
	constexpr UInt32 kBeginTargetGroup = 0xB6B2A0, kEndTargetGroup = 0xB6B330, kDefaultTargetGroupSlot = 0xC8;
	constexpr UInt32 kSceneGraph = 0x11DEB7C, kCullingProcOffset = 0xB4;
	constexpr UInt32 kPushCullMode = 0xC4F270, kPopCullMode = 0xC4F2D0, kSetAccumulator = 0x4A0FD0;
	constexpr UInt32 kAccumulateGeometry = 0xB6BEE0, kRenderScene = 0xB6C0D0;
	constexpr UInt32 kCullAllPass = 1, kClearDepth = 4;
	constexpr UInt32 kCameraFrustum = 0xDC, kCameraPort = 0x100;

	struct Report {
		double drop = 0, studio = 0, clone = 0, livery = 0, build = 0, attach = 0;
		float radius = 0;
		bool built = false, pending = false;
	};

	static NiNode* s_root = nullptr;
	static NiNode* s_turntable = nullptr;
	static NiNode* s_offset = nullptr;
	static NiAVObject* s_studio = nullptr;
	static NiAVObject* s_model = nullptr;
	static NiAVObject* s_camera = nullptr;
	static char s_modelPath[MAX_PATH] = {};
	static UInt32 s_formID = 0, s_drawSerial = 0;
	static float s_yaw = 0, s_turnHold = 0, s_zoom = 1;
	static LONGLONG s_lastTick = 0;
	static LARGE_INTEGER s_tickRate = {};
	static float s_view[4] = {};
	static Report s_report;

	static LONGLONG Ticks()
	{
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		if (!s_tickRate.QuadPart) QueryPerformanceFrequency(&s_tickRate);
		return now.QuadPart;
	}

	static double Ms(LONGLONG from, LONGLONG to) { return (double)(to - from) * 1000.0 / (double)s_tickRate.QuadPart; }

	static void AddRef(NiAVObject* object) { InterlockedIncrement((volatile LONG*)&object->m_uiRefCount); }

	static void ReleaseRef(NiAVObject* object)
	{
		if (!InterlockedDecrement((volatile LONG*)&object->m_uiRefCount)) object->Free();
	}

	//a collision object drives its node's world transform from a rigid body that is in no havok world here,
	//which pins the vehicle at the origin, same strip as the passenger clones
	static void StripCollision(NiAVObject* object, unsigned depth)
	{
		if (!object || depth > 48) return;
		if (bhkNiCollisionObject* collision = object->m_collisionObject) {
			object->m_collisionObject = nullptr;
			if (!InterlockedDecrement((volatile LONG*)&collision->m_uiRefCount)) collision->Free();
		}
		NiNode* node = object->GetNiNode();
		for (UInt32 i = 0; node && i < node->m_children.Size(); i++)
			StripCollision(node->m_children.data[i], depth + 1);
	}

	static NiAVObject* Clone(NiAVObject* source)
	{
		NiAVObject* clone = source ? static_cast<NiAVObject*>(source->Clone()) : nullptr;
		if (clone) AddRef(clone);
		return clone;
	}

	static bool ModelPath(TESForm* form, char (&result)[MAX_PATH])
	{
		TESModel* model = form ? CdeclCall<TESModel*>(kDynamicCast, form, 0, kRttiForm, kRttiModel, 0) : nullptr;
		const char* path = model ? model->nifPath.m_data : nullptr;
		if (!path || !*path) return false;
		int count = snprintf(result, sizeof(result), _strnicmp(path, "meshes\\", 7) ? "Meshes\\%s" : "%s", path);
		return count > 0 && count < sizeof(result);
	}

	static NiNode* NewNode()
	{
		void* memory = CdeclCall<void*>(kNiNew, 0xAC);
		return memory ? ThisCall<NiNode*>(kNiNodeCtor, memory, 0) : nullptr;
	}

	static NiNode* SceneNode() { return CdeclCall<NiNode*>(kGetShadowSceneNode, 1); }

	static void UpdateNode(NiAVObject* node)
	{
		NiUpdateData data = {};
		ThisCall<void>(kUpdate, node, &data);
	}

	//union of the visible geometry's world bounds, hidden subtrees like headlight beams stay out
	static const float* VisibleBound(NiAVObject* object, float* scratch)
	{
		const float* bound = (const float*)object->m_kWorldBound;
		//a skinned shape's world bound comes from its bones, which the first pass has not
		//reached when the shape sits above them, so its model-space data bound is placed
		//through the shape's own world transform instead
		NiGeometry* geometry = object->GetNiGeometry();
		if (geometry && geometry->skinInstance && geometry->geometryData) {
			const NiBound& data = geometry->geometryData->bounds;
			const NiTransform& world = object->m_transformWorld;
			const NiMatrix33& r = world.rotate;
			scratch[0] = world.translate.x + world.scale * (r.cr[0][0] * data.center.x + r.cr[0][1] * data.center.y + r.cr[0][2] * data.center.z);
			scratch[1] = world.translate.y + world.scale * (r.cr[1][0] * data.center.x + r.cr[1][1] * data.center.y + r.cr[1][2] * data.center.z);
			scratch[2] = world.translate.z + world.scale * (r.cr[2][0] * data.center.x + r.cr[2][1] * data.center.y + r.cr[2][2] * data.center.z);
			scratch[3] = world.scale * data.radius;
			bound = scratch;
		}
		if (!bound || !std::isfinite(bound[3]) || bound[3] <= 0) return nullptr;
		return std::isfinite(bound[0]) && std::isfinite(bound[1]) && std::isfinite(bound[2]) ? bound : nullptr;
	}

	//with centre null it grows the box, otherwise the sphere about centre that holds every piece
	static void Measure(NiAVObject* object, float* lo, float* hi, const float* centre, float& radius, unsigned depth)
	{
		if (!object || depth > 48 || (object->m_flags & NiAVObject::kNiFlag_Hidden)) return;
		if (object->GetNiGeometry()) {
			float scratch[4];
			const float* bound = VisibleBound(object, scratch);
			if (!bound) return;
			if (centre) {
				float dx = bound[0] - centre[0], dy = bound[1] - centre[1], dz = bound[2] - centre[2];
				float reach = std::sqrt(dx * dx + dy * dy + dz * dz) + bound[3];
				if (reach > radius) radius = reach;
				return;
			}
			for (int axis = 0; axis < 3; axis++) {
				if (bound[axis] - bound[3] < lo[axis]) lo[axis] = bound[axis] - bound[3];
				if (bound[axis] + bound[3] > hi[axis]) hi[axis] = bound[axis] + bound[3];
			}
			return;
		}
		NiNode* node = object->GetNiNode();
		if (!node) return;
		for (UInt32 i = 0; i < node->m_children.Size(); i++)
			Measure(node->m_children.data[i], lo, hi, centre, radius, depth + 1);
	}

	static void Park(PlayerCharacter* pc)
	{
		s_root->m_transformLocal.translate = {pc->position.x, pc->position.y, pc->position.z + kAltitude};
	}

	static void Flush(double frame)
	{
		if (!s_report.pending) return;
		s_report.pending = false;
		char first[24];
		if (frame >= 0) sprintf_s(first, "%.2f ms", frame);
		else strcpy_s(first, "not drawn");
		if (s_report.built)
			Log("showroom: built %08X %s radius %.1f in %.2f ms (drop %.2f, studio %.2f, clone %.2f, livery %.2f), attach %.2f ms, first frame %s",
				s_formID, s_modelPath, s_report.radius, s_report.build, s_report.drop, s_report.studio, s_report.clone,
				s_report.livery, s_report.attach, first);
		else Log("showroom: shown %08X %s from the kept scene, attach %.2f ms, first frame %s", s_formID, s_modelPath, s_report.attach, first);
		s_report.built = false;
	}

	//the root is out of the menu scene graph whenever the scene is not attached
	static void Detach()
	{
		Flush(-1);
		++s_drawSerial;
		NiNode* parent = s_root ? s_root->m_parent : nullptr;
		if (!parent) return;
		parent->RemoveObject(s_root);
		if (NiNode* ssn = SceneNode()) ThisCall<void>(kRemoveAllSceneLights, ssn);
	}

	static bool Attach()
	{
		NiNode* ssn = SceneNode();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!ssn || !pc || !s_root || !s_model) {
			Log("showroom: attach failed for %08X", s_formID);
			return false;
		}
		LONGLONG start = Ticks();
		Park(pc);
		ssn->AddObject(s_root, true);
		UpdateNode(s_root);
		ThisCall<void>(kAddAllLightsFromNode, ssn, s_root, 1024.0f);
		s_report.attach = Ms(start, Ticks());
		s_report.pending = true;
		return true;
	}

	static void DropModel()
	{
		if (s_model) {
			if (NiNode* parent = s_model->m_parent) parent->RemoveObject(s_model);
			ReleaseRef(s_model);
		}
		s_model = nullptr;
		s_formID = 0;
	}

	static void Free()
	{
		if (s_root && s_root->m_parent) Detach();
		if (!s_root && !s_studio && !s_model && !s_camera) return;
		LONGLONG start = Ticks();
		if (s_root) {
			ThisCall<void>(kClearChildren, s_root);
			ReleaseRef(s_root);
		}
		if (s_camera) ReleaseRef(s_camera);
		if (s_model) ReleaseRef(s_model);
		if (s_studio) ReleaseRef(s_studio);
		s_root = s_turntable = s_offset = nullptr;
		s_studio = s_model = s_camera = nullptr;
		Log("showroom: freed %08X %s in %.2f ms", s_formID, s_modelPath, Ms(start, Ticks()));
		s_modelPath[0] = 0;
		s_formID = 0;
	}

	//the studio, its camera and the turntable are built once and every vehicle hangs off the offset node
	static bool BuildStudio()
	{
		s_studio = Clone(ShowroomLoading::Studio());
		s_root = NewNode();
		if (s_root) AddRef(s_root);
		s_turntable = NewNode();
		s_offset = NewNode();
		s_camera = s_studio ? CdeclCall<NiAVObject*>(kGetBlockByName, s_studio, "object1") : nullptr;
		if (s_camera) AddRef(s_camera);
		if (s_studio && s_root && s_turntable && s_offset && s_camera) {
			s_studio->m_flags |= NiAVObject::kNiFlag_IgnoreFade;
			s_root->AddObject(s_studio, true);
			s_root->AddObject(s_turntable, true);
			s_turntable->AddObject(s_offset, true);
			return true;
		}
		Log("showroom: studio build failed (studio %d camera %d)", s_studio != nullptr, s_camera != nullptr);
		if (s_turntable) {
			AddRef(s_turntable);
			ReleaseRef(s_turntable);
		}
		if (s_offset) {
			AddRef(s_offset);
			ReleaseRef(s_offset);
		}
		s_turntable = s_offset = nullptr;
		Free();
		return false;
	}

	static bool Build(UInt32 formID, const char* path)
	{
		LONGLONG start = Ticks();
		s_report = {};
		DropModel();
		LONGLONG dropped = Ticks();
		TESForm* form = CdeclCall<TESForm*>(kLookupForm, formID);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !ModelPath(form, s_modelPath) || _stricmp(s_modelPath, path)) return false;
		if (!s_root && !BuildStudio()) return false;
		LONGLONG studio = Ticks();
		s_model = Clone(ShowroomLoading::Vehicle());
		if (!s_model) {
			Log("showroom: build failed for %08X %s (model clone)", formID, s_modelPath);
			return false;
		}
		StripCollision(s_model, 0);
		LONGLONG cloned = Ticks();
		LiveryParts::ApplyModel(form, s_model, "showroom");
		LONGLONG painted = Ticks();
		s_formID = formID;
		s_model->m_flags |= NiAVObject::kNiFlag_IgnoreFade;
		NiMatrix33& spin = s_turntable->m_transformLocal.rotate;
		for (int row = 0; row < 3; row++)
			for (int column = 0; column < 3; column++) spin.cr[row][column] = row == column ? 1.0f : 0.0f;
		s_turntable->m_transformLocal.scale = 1;
		s_offset->m_transformLocal.translate = {0, 0, 0};
		s_offset->AddObject(s_model, true);
		Park(pc);
		UpdateNode(s_root);
		float lo[3] = { FLT_MAX, FLT_MAX, FLT_MAX }, hi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
		float radius = 0;
		Measure(s_model, lo, hi, nullptr, radius, 0);
		//relative to the model's own world origin, which holds whether the bounds are world or still local
		const NiVector3& origin = s_model->m_transformWorld.translate;
		if (lo[0] <= hi[0]) {
			float centre[3] = { (lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f };
			Measure(s_model, lo, hi, centre, radius, 0);
			s_offset->m_transformLocal.translate = { origin.x - centre[0], origin.y - centre[1], origin.z - centre[2] };
		}
		if (!std::isfinite(radius) || radius < 1) radius = kRadius;
		s_turntable->m_transformLocal.scale = kRadius / radius;
		LONGLONG end = Ticks();
		s_report.drop = Ms(start, dropped);
		s_report.studio = Ms(dropped, studio);
		s_report.clone = Ms(studio, cloned);
		s_report.livery = Ms(cloned, painted);
		s_report.build = Ms(start, end);
		s_report.radius = radius;
		s_report.built = true;
		return true;
	}

	struct Host {
		bool Resolve(UInt32 formID, char (&path)[MAX_PATH]) { return ModelPath(CdeclCall<TESForm*>(kLookupForm, formID), path); }

		void Select(UInt32 formID, const char* path) { ShowroomLoading::Select(formID, path); }

		//a new request starts the view where a fresh scene does
		void Reset()
		{
			s_yaw = 0.6f;
			s_zoom = 1;
			s_turnHold = 0;
			s_lastTick = 0;
		}

		void Tick() { ShowroomLoading::Update(); }

		ShowroomLoading::Status Current() { return ShowroomLoading::Current(); }

		void Clear() { ShowroomLoading::Clear(); }

		bool Build(UInt32 formID, const char* path) { return Showroom::Build(formID, path); }

		bool Attach() { return Showroom::Attach(); }

		void Detach() { Showroom::Detach(); }

		void Free() { Showroom::Free(); }
	};

	static Host s_previewHost;
	static ShowroomLoading::PreviewState<Host> s_preview(s_previewHost);

	static void Place(float width, float height)
	{
		float x0 = s_view[0], y0 = s_view[1], x1 = s_view[2], y1 = s_view[3];
		float* port = (float*)((UInt8*)s_camera + kCameraPort);
		port[0] = x0 / width;
		port[1] = x1 / width;
		port[2] = 1 - y0 / height;
		port[3] = 1 - y1 / height;
		float halfV = kHalfTanV, halfH = halfV * (x1 - x0) / (y1 - y0);
		float* frustum = (float*)((UInt8*)s_camera + kCameraFrustum);
		frustum[0] = -halfH;
		frustum[1] = halfH;
		frustum[2] = halfV;
		frustum[3] = -halfV;
		frustum[4] = kNear;
		frustum[5] = kFar;
		*((UInt8*)s_camera + kCameraFrustum + 24) = 0;
		float distance = kRadius * 0.62f / halfV;
		if (kRadius * 1.05f / halfH > distance) distance = kRadius * 1.05f / halfH;
		distance *= s_zoom;
		float c = std::cos(kPitch), s = std::sin(kPitch);
		//camera columns are direction, up, right
		float dir[3] = { 0, c, -s }, up[3] = { 0, s, c }, right[3] = { 1, 0, 0 };
		NiMatrix33& rotate = s_camera->m_transformLocal.rotate;
		for (int row = 0; row < 3; row++) {
			rotate.cr[row][0] = dir[row];
			rotate.cr[row][1] = up[row];
			rotate.cr[row][2] = right[row];
		}
		s_camera->m_transformLocal.translate = { -dir[0] * distance, -dir[1] * distance, -dir[2] * distance };
		s_camera->m_transformLocal.scale = 1;
		float cy = std::cos(s_yaw), sy = std::sin(s_yaw);
		NiMatrix33& spin = s_turntable->m_transformLocal.rotate;
		spin.cr[0][0] = cy; spin.cr[0][1] = -sy; spin.cr[0][2] = 0;
		spin.cr[1][0] = sy; spin.cr[1][1] = cy; spin.cr[1][2] = 0;
		spin.cr[2][0] = 0; spin.cr[2][1] = 0; spin.cr[2][2] = 1;
		UpdateNode(s_root);
	}

	//only the frame's last queued draw renders, the full screen showroom covers the garage's
	static void RenderCallback(const ImDrawList*, const ImDrawCmd* command)
	{
		if ((uintptr_t)command->UserCallbackData != s_drawSerial) return;
		void* renderer = *(void**)kRenderer;
		void* sceneGraph = *(void**)kSceneGraph;
		void* cull = sceneGraph ? *(void**)((UInt8*)sceneGraph + kCullingProcOffset) : nullptr;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		void* accumulator = ui ? ui->shaderAccum090 : nullptr;
		NiNode* ssn = SceneNode();
		ImVec2 display = ImGui::GetIO().DisplaySize;
		if (!s_root || !s_camera || !renderer || !cull || !accumulator || !ssn || display.x < 1 || display.y < 1) return;
		void* group = (*(void*(__thiscall**)(void*))(*(UInt32*)renderer + kDefaultTargetGroupSlot))(renderer);
		if (!group) return;
		LONGLONG start = Ticks();
		ConfigMenuRenderer::RestoreEngineState();
		if (!ThisCall<bool>(kBeginTargetGroup, renderer, group, 0)) {
			ConfigMenuRenderer::CaptureEngineState();
			return;
		}
		Place(display.x, display.y);
		ThisCall<void>(kClearBuffer, renderer, 0, kClearDepth);
		ThisCall<void>(kPushCullMode, cull, kCullAllPass);
		ThisCall<void>(kSetAccumulator, cull, accumulator);
		CdeclCall<void>(kAccumulateGeometry, s_camera, ssn, cull);
		CdeclCall<void>(kRenderScene, s_camera, accumulator);
		ThisCall<void>(kSetAccumulator, cull, nullptr);
		ThisCall<void>(kPopCullMode, cull);
		ThisCall<bool>(kEndTargetGroup, renderer);
		ConfigMenuRenderer::CaptureEngineState();
		Flush(Ms(start, Ticks()));
	}

	bool Draw(ImDrawList* draw, float x0, float y0, float x1, float y1, UInt32 formID)
	{
		if (!draw || !formID || x1 - x0 < 8 || y1 - y0 < 8) return false;
		LONGLONG now = Ticks();
		View view = s_preview.Draw(formID, (double)now / (double)s_tickRate.QuadPart);
		if (view == View::None) return false;
		if (view == View::Loading) {
			constexpr char text[] = "Loading preview...";
			ImVec2 size = ImGui::CalcTextSize(text);
			draw->AddText(ImVec2((x0 + x1 - size.x) * 0.5f, (y0 + y1 - size.y) * 0.5f),
				ImGui::GetColorU32(ImGuiCol_TextDisabled), text);
			return true;
		}
		float dt = s_lastTick ? (float)(Ms(s_lastTick, now) / 1000.0) : 0;
		s_lastTick = now;
		if (dt > 0 && dt < 0.25f) {
			if (s_turnHold > 0) s_turnHold -= dt;
			else s_yaw = std::fmod(s_yaw + dt * kSpinRate, 6.2831853f);
		}
		s_view[0] = x0; s_view[1] = y0; s_view[2] = x1; s_view[3] = y1;
		draw->AddCallback(RenderCallback, (void*)(uintptr_t)++s_drawSerial);
		draw->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
		return true;
	}

	void Turn(float radians)
	{
		if (!std::isfinite(radians) || radians == 0) return;
		s_yaw = std::fmod(s_yaw + radians, 6.2831853f);
		s_turnHold = kTurnHold;
	}

	void Zoom(float steps)
	{
		if (!std::isfinite(steps) || steps == 0) return;
		s_zoom *= std::pow(kZoomStep, steps);
		s_zoom = s_zoom < kZoomNear ? kZoomNear : s_zoom > kZoomFar ? kZoomFar : s_zoom;
	}

	void Update() { s_preview.Update(); }
	NiAVObject* Model(UInt32 formID) { return formID && formID == s_formID ? s_model : nullptr; }

	void EndFrame() { s_preview.EndFrame(); }

	void Hide() { s_preview.Hide(); }

	void Release() { s_preview.Release(); }
}
