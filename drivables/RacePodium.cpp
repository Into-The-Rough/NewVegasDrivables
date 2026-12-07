#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/netimmerse.h"
#include "internal/utility.h"
#include "camera/RiderFirstPerson.h"
#include "RacePodium.h"
#include "RacePodiumPolicy.h"
#include "RacePodiumTexture.h"
#include "RenderDevice.h"
#include "SceneApi.h"
#include "Log.h"
#include <Windows.h>
#include <cstring>

namespace Drivables::RacePodium {
	using namespace RacePodiumPolicy;

	constexpr UInt32 kSize = 512;
	//ARGB
	constexpr UInt32 kBackdrop = 0xFF0B0F0B;
	//the engine's render of a scene to a texture, run as the local map 0x54E830 and JIP's GenerateRenderedTexture run it
	constexpr UInt32 kCreateRenderedTexture = 0xB6D170, kBeginOffscreenFrame = 0xB6B8D0, kEndOffscreenFrame = 0xB6B790;
	constexpr UInt32 kAccumulateGeometry = 0xB6BEE0, kRenderScene = 0xB6C0D0;
	constexpr UInt32 kAccumulatorCtor = 0xB660D0, kCullingProcessCtor = 0x4A0EB0, kSetAccumulator = 0x4A0FD0;
	constexpr UInt32 kNiNew = 0xAA13E0, kUpdate = 0xA59C60;
	constexpr UInt32 kCurrentAccumulator = 0x11F95EC, kSetCurrentAccumulator = 0xB54AC0;
	constexpr UInt32 kTargetStackDepth = 0x11FA020;
	constexpr UInt32 kShownFlags = NiAVObject::kNiFlag_Hidden | NiAVObject::kNiFlag_Culled;

	struct Slot {
		void* texture = nullptr;
		char name[kNameSize] = {};
	};

	static Field s_field;
	static Slot s_slots[kPlaces];
	static bool s_shown = false;
	static void* s_device = nullptr;
	static NiCamera* s_camera = nullptr;
	static BSCullingProcess* s_cull = nullptr;
	static BSShaderAccumulator* s_accumulator = nullptr;

	//made once and never freed, as JIP keeps its own: the engine's globals go on naming the last camera and accumulator drawn with
	static bool Tools()
	{
		if (!s_camera && (s_camera = NiCamera::Create())) s_camera->m_uiRefCount = 1;
		if (!s_accumulator) {
			if (void* memory = CdeclCall<void*>(kNiNew, sizeof(BSShaderAccumulator))) {
				//the constructor leaves unset the water and clip plane switches 0xB65AE0 and 0xB65C60 read
				memset(memory, 0, sizeof(BSShaderAccumulator));
				//the arguments every engine caller passes
				s_accumulator = ThisCall<BSShaderAccumulator*>(kAccumulatorCtor, memory, 99, 1, 759);
				s_accumulator->m_uiRefCount = 2;
			}
		}
		if (!s_cull && s_accumulator) {
			if (void* memory = CdeclCall<void*>(kNiNew, sizeof(BSCullingProcess))) {
				memset(memory, 0, sizeof(BSCullingProcess));
				s_cull = ThisCall<BSCullingProcess*>(kCullingProcessCtor, memory, 0);
				s_cull->topCullMode = kCull_IgnoreMultiBounds;
				ThisCall<void>(kSetAccumulator, s_cull, s_accumulator);
			}
		}
		return s_camera && s_accumulator && s_cull;
	}

	static void Aim(const Shot& shot)
	{
		const Vec* axes[3] = {&shot.direction, &shot.up, &shot.right};
		NiMatrix33& rotate = s_camera->m_transformLocal.rotate;
		//camera columns are direction, up, right
		for (int column = 0; column < 3; column++) {
			rotate.cr[0][column] = axes[column]->x;
			rotate.cr[1][column] = axes[column]->y;
			rotate.cr[2][column] = axes[column]->z;
		}
		NiVector3& eye = s_camera->m_transformLocal.translate;
		eye.x = shot.eye.x;
		eye.y = shot.eye.y;
		eye.z = shot.eye.z;
		s_camera->m_transformLocal.scale = 1;
		NiFrustum& frustum = s_camera->frustum;
		frustum.viewPort.l = frustum.viewPort.b = -shot.halfTan;
		frustum.viewPort.r = frustum.viewPort.t = shot.halfTan;
		frustum.dNear = shot.nearPlane;
		frustum.dFar = shot.farPlane;
		frustum.ortho = false;
		s_camera->viewPort.l = s_camera->viewPort.b = 0;
		s_camera->viewPort.r = s_camera->viewPort.t = 1;
		NiUpdateData data;
		ThisCall<void>(kUpdate, s_camera, &data);
	}

	static bool Bone(NiNode* root, const char* name, Vec& out)
	{
		NiAVObject* bone = CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, name);
		if (!bone) return false;
		const NiVector3& at = bone->m_transformWorld.translate;
		out = {at.x, at.y, at.z};
		return true;
	}

	static void* Portrait(TESObjectREFR* subject, bool player, NiDX9Renderer* renderer, NiRenderTargetGroup* group,
		ShadowSceneNode* scene, const char*& outcome)
	{
		NiNode* root = subject->GetRefNiNode();
		Vec head, left, right;
		Shot shot;
		outcome = "no body loaded";
		if (!root) return nullptr;
		outcome = "no head";
		if (!Bone(root, "Bip01 Head", head)) return nullptr;
		bool shoulders = Bone(root, "Bip01 L Clavicle", left) && Bone(root, "Bip01 R Clavicle", right);
		if (!Frame(head, left, right, shoulders, subject->rotation.z, shot)) return nullptr;
		//only the player's body is hidden as a matter of course, first person hides it at 0x951A10
		outcome = "body hidden";
		if ((root->m_flags & NiAVObject::kNiFlag_Hidden) && !player) return nullptr;
		Aim(shot);
		InterlockedIncrement((volatile LONG*)&root->m_uiRefCount);
		UInt32 flags = root->m_flags;
		//0xC4EE90 drops a root the actor culler marked unseen by the main camera, with no frustum test of its own
		root->m_flags &= ~kShownFlags;
		void* surface = nullptr;
		CdeclCall<void>(kBeginOffscreenFrame, kClrFlag_All, group);
		//a lost device opens no frame and binds no target
		if (renderer->frameState == NiRenderer::kFrmState_InsideOffscreenFrame && renderer->renderTargetGroup
			&& renderer->currentRTGroup == group) {
			CdeclCall<void>(kAccumulateGeometry, s_camera, scene, s_cull);
			CdeclCall<void>(kRenderScene, s_camera, s_accumulator);
			surface = RacePodiumTexture::Bound(renderer->device);
		}
		CdeclCall<void>(kEndOffscreenFrame);
		//the fade bits the cull wrote stay as the engine left them
		root->m_flags = (root->m_flags & ~kShownFlags) | (flags & kShownFlags);
		NiReleaseObject(root);
		outcome = "no frame opened";
		if (!surface) return nullptr;
		void* texture = RacePodiumTexture::Make(renderer->device, surface, kSize, kBackdrop);
		outcome = texture ? "portrait" : "nothing drawn or read back";
		return texture;
	}

	static TESObjectREFR* Subject(UInt32 driver)
	{
		TESForm* form = driver ? LookupForm(driver) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() ? ref : nullptr;
	}

	//a reset fails while a default pool texture is held, and portraits are only default pool on d3d9ex
	static bool OnDeviceReset(bool before, void*)
	{
		if (before && RenderDeviceEx())
			for (Slot& slot : s_slots) {
				RacePodiumTexture::Free(slot.texture);
				slot.texture = nullptr;
			}
		return true;
	}

	static unsigned Shoot(const Finisher* podium, unsigned places)
	{
		NiDX9Renderer* renderer = NiDX9Renderer::GetSingleton();
		BSTextureManager* textures = BSTextureManager::GetSingleton();
		ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!renderer || !renderer->device || !textures || !scene || !pc || !Tools()) return 0;
		static NiDX9Renderer* s_resetOwner = nullptr;
		if (renderer != s_resetOwner) {
			ThisCall<UInt32>(0x86BAE0, renderer, OnDeviceReset, (void*)nullptr);
			s_resetOwner = renderer;
		}
		//0xB6B8D0 opens a frame of its own only when none is open, and 0xB6B790 empties the whole target stack
		if (renderer->frameState != NiRenderer::kFrmState_OutsideFrame || renderer->renderTargetGroup
			|| *(UInt32*)kTargetStackDepth) {
			Log("race podium: renderer busy, frame state %u", (unsigned)renderer->frameState);
			return 0;
		}
		//a square power of two needs no rounding up, the manager lends its depth buffer when that fits
		BSRenderedTexture* target = ThisCall<BSRenderedTexture*>(kCreateRenderedTexture, textures, 0, kSize, kSize,
			D3DFMT_X8R8G8B8, 0, 0, 0, 0, 0, 0);
		if (!target) return 0;
		InterlockedIncrement((volatile LONG*)&target->m_uiRefCount);
		unsigned faces = 0;
		if (NiRenderTargetGroup* group = target->targetGroups[0]) {
			NiRefObject* current = *(NiRefObject**)kCurrentAccumulator;
			if (current) InterlockedIncrement((volatile LONG*)&current->m_uiRefCount);
			UInt32 background = renderer->backgroundColor;
			bool lightsHeld = scene->noLightProcessing;
			NiNode* arms = pc->node1stPerson;
			bool armsShown = arms && !(arms->m_flags & NiAVObject::kNiFlag_Hidden);
			renderer->backgroundColor = kBackdrop;
			scene->noLightProcessing = true;
			//slot 0 of every lighting pass is the sun of the accumulator's scene
			s_accumulator->shadowScene = scene;
			if (armsShown) arms->Hide();
			for (unsigned i = 0; i < places; ++i) {
				const char* outcome = "no body in the world";
				TESObjectREFR* subject = podium[i].player ? pc : Subject(podium[i].driver);
				if (subject) {
					//first person riding shrinks the head bone out of the eye's way
					bool shrunk = podium[i].player && RiderFirstPerson::Hidden();
					if (shrunk) RiderFirstPerson::Reset();
					s_slots[i].texture = Portrait(subject, podium[i].player, renderer, group, scene, outcome);
					if (shrunk) RiderFirstPerson::Apply(pc, true);
				}
				faces += s_slots[i].texture != nullptr;
				Log("race podium: place %u %s driver %08X: %s", i + 1, s_slots[i].name, podium[i].driver, outcome);
			}
			if (armsShown) arms->Show();
			scene->noLightProcessing = lightsHeld;
			renderer->backgroundColor = background;
			CdeclCall<void>(kSetCurrentAccumulator, current);
			if (current) NiReleaseObject(current);
		}
		NiReleaseObject(target);
		s_device = renderer->device;
		return faces;
	}

	static const char* PlayerName()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESForm* base = pc ? pc->baseForm : nullptr;
		const char* name = base && base->typeID == kFormType_TESNPC ? ((TESNPC*)base)->fullName.name.m_data : nullptr;
		return name && *name ? name : nullptr;
	}

	void Offer(UInt32 driver, const char* name, bool player, bool finished, bool remote, float time)
	{
		s_field.Offer(driver, name, player, finished, remote, time);
	}

	void Capture()
	{
		Finisher podium[kPlaces];
		unsigned places = s_field.Podium(podium);
		Release();
		if (!places) return;
		for (unsigned i = 0; i < places; ++i) {
			const char* own = podium[i].player ? PlayerName() : nullptr;
			strncpy_s(s_slots[i].name, own ? own : podium[i].name, _TRUNCATE);
		}
		s_shown = true;
		DWORD start = GetTickCount();
		unsigned faces = Shoot(podium, places);
		Log("race podium: %u places, %u portraits, %lu ms", places, faces, GetTickCount() - start);
	}

	void Release()
	{
		for (Slot& slot : s_slots) {
			RacePodiumTexture::Free(slot.texture);
			slot = {};
		}
		s_field.Clear();
		s_shown = false;
		s_device = nullptr;
	}

	bool Shown() { return s_shown; }

	const char* Name(unsigned place) { return place < kPlaces ? s_slots[place].name : ""; }

	void* Texture(unsigned place)
	{
		//a texture belongs to the device that made it
		if (place >= kPlaces || s_device != GetRenderDevice()) return nullptr;
		return s_slots[place].texture;
	}
}
