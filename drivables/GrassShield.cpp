#include "dynamics/VehiclePresentation.h"
#include "VehicleProfiles.h"
#include "drivables/GrassShield.h"
#include "drivables/Log.h"
#include "drivables/GrassShaderLayout.h"
#include "drivables/OneBody.h"
#include "drivables/RideApi.h"
#include "drivables/SceneApi.h"
#include "dynamics/GrassMask.h"
#include "drivables/GrassShieldProfiles.h"
#include <atomic>
#include <mutex>
#include <limits>
#include "nvse/nvse/SafeWrite.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Drivables::GrassShield
{
	//xnvse has no grass-instance or shader-reload primitive; keep the native draw copy
	namespace
	{
		constexpr UInt32 kGrassLowDetailCall = 0xBABC8B;
		constexpr UInt32 kGrassHighDetailCall = 0xBABD9B;
		constexpr UInt32 kInstanceDataCall = 0xBACBA8;
		constexpr UInt32 kTallGrassShaderSingleton = 0x11F9550;
		constexpr UInt32 kGrassShaderCount = 24;
		constexpr unsigned kMaxGrassInstances = 228;
		struct Candidate { UInt32 id=0; const GrassMask::Profile* profile=nullptr; float distance=0; };
		struct Frame {
			unsigned count=0, generation=0;
			GrassMask::Volume volumes[GrassMask::kCapacity]{};
		};
		Candidate s_nearby[GrassMask::kCapacity];
		unsigned s_nearbyCount=0, s_lastCount=~0u;
		UInt32 s_lastVehicle=0;
		float s_scanWait=0, s_logWait=0;
		NiVector3 s_scanOrigin;
		Frame s_frame;
		std::mutex s_frameMutex;
		std::atomic_uint s_generation{1}, s_batches{0}, s_hidden{0};
		typedef HRESULT(WINAPI* D3DXAssembleShaderFn)(const char*, UInt32,
			const void*, void*, DWORD, void**, void**);
		typedef HRESULT(WINAPI* D3DXDisassembleShaderFn)(const DWORD*, BOOL,
			const char*, void**);
		typedef void* (__thiscall* CreateVertexShaderFn)(void*, const char*, void*,
			const char*, const char*);
		typedef int(__thiscall* InstanceDataFn)(TallGrassView*, NiGeometry*, GrassPropertyView*);

		enum PatchResult
		{
			kPatchFailed,
			kPatchAlreadyPresent,
			kPatchApplied
		};

		CallDetour s_lowDetailDetour;
		CallDetour s_highDetailDetour;
		D3DXAssembleShaderFn s_assemble = nullptr;
		D3DXDisassembleShaderFn s_disassemble = nullptr;
		CallDetour s_instanceDetour;
		bool s_installed = false;
		std::atomic_bool s_patchHealthy{false};
		UInt32 s_createdPatched = 0;
		UInt32 s_createdFailed = 0;

		void** ComVtbl(void* object)
		{
			return *(void***)object;
		}

		void ComRelease(void* object)
		{
			if (object)
				((ULONG(__stdcall*)(void*))ComVtbl(object)[2])(object);
		}

		void* BufferPointer(void* buffer)
		{
			return ((void* (__stdcall*)(void*))ComVtbl(buffer)[3])(buffer);
		}

		void* GetDevice()
		{
			auto renderer = NiDX9Renderer::GetSingleton();
			return renderer ? renderer->device : nullptr;
		}

		bool IsGrassShader(const char* filename)
		{
			return filename && !strncmp(filename, "GRASS2", 6);
		}

		char* PatchDisassembly(const char* text, bool& alreadyPresent)
		{
			alreadyPresent = false;
			if (!text) return nullptr;
			if (strstr(text, "def c250, -32768") && strstr(text, "sge r8.w, r8.w, c250.x")) {
				alreadyPresent = true;
				return nullptr;
			}
			if (strstr(text, "r8") || strstr(text,"c250")) return nullptr;

			const char* lines[512];
			int lengths[512];
			int lineCount = 0;
			const char* cursor = text;
			while (*cursor && lineCount < 512) {
				const char* newline = strchr(cursor, '\n');
				int length = newline ? (int)(newline - cursor) : (int)strlen(cursor);
				lines[lineCount] = cursor;
				lengths[lineCount++] = length;
				if (!newline) break;
				cursor = newline + 1;
			}
			if (lineCount >= 512) return nullptr;

			int anchorLine = -1;
			int versionLine = -1;
			int positionRegister = -1;
			int finalTransformLine = -1;
			int finalTransformRegister = -1;
			char line[256];
			for (int i = 0; i < lineCount; ++i) {
				if (lengths[i] >= (int)sizeof(line)) continue;
				memcpy(line, lines[i], lengths[i]);
				line[lengths[i]] = '\0';
				char* end = line + lengths[i];
				while (end > line && (end[-1] == '\r' || end[-1] == ' '
					|| end[-1] == '\t')) *--end = '\0';
				const char* instruction = line;
				while (*instruction == ' ' || *instruction == '\t') ++instruction;
				if (!strcmp(instruction,"vs_2_0") || !strcmp(instruction,"vs_3_0")) versionLine=i;
				if (!strncmp(instruction, "add r", 5) && strstr(instruction, ".xyz,")) {
					const char* instance = "c20[a0.x]";
					size_t instructionLength = strlen(instruction);
					size_t instanceLength = strlen(instance);
					if (instructionLength > instanceLength
						&& !strcmp(instruction + instructionLength - instanceLength, instance)) {
						anchorLine = i;
						positionRegister = atoi(instruction + 5);
					}
				}
				if (!strncmp(instruction, "dp4 ", 4)
					&& (strstr(instruction, ", c9,") || strstr(instruction, ", c10,")
						|| strstr(instruction, ", c11,") || strstr(instruction, ", c12,"))) {
					if (const char* source = strrchr(instruction, 'r')) {
						finalTransformLine = i;
						finalTransformRegister = atoi(source + 1);
					}
				}
			}
			if (versionLine < 0 || anchorLine < 0 || finalTransformLine < anchorLine
				|| finalTransformRegister != positionRegister) return nullptr;

			char block[256];
			snprintf(block, sizeof(block),
				"    mov r8.w, c20[a0.x].w\n"
				"    sge r8.w, r8.w, c250.x\n"
				"    mov r8.xyz, c20[a0.x]\n"
				"    add r8.xyz, r%d, -r8\n"
				"    mad r%d.xyz, r8, r8.w, c20[a0.x]\n",
				positionRegister, positionRegister);

			const char* marker="    def c250, -32768, 0, 0, 0\n";
			size_t capacity = strlen(text) + strlen(block) + strlen(marker) + 16;
			char* output = (char*)malloc(capacity);
			if (!output) return nullptr;
			char* write = output;
			for (int i = 0; i < lineCount; ++i) {
				memcpy(write, lines[i], lengths[i]);
				write += lengths[i];
				*write++ = '\n';
				if (i==versionLine) {
					size_t length=strlen(marker); memcpy(write,marker,length); write+=length;
				}
				if (i == anchorLine) {
					size_t blockLength = strlen(block);
					memcpy(write, block, blockLength);
					write += blockLength;
				}
			}
			*write = '\0';
			return output;
		}

		PatchResult BuildReplacement(void* original, const char* name, void*& replacement)
		{
			replacement = nullptr;
			if (!original) return kPatchFailed;
			auto getFunction = (HRESULT(__stdcall*)(void*, void*, UInt32*))
				ComVtbl(original)[4];
			UInt32 size = 0;
			if (FAILED(getFunction(original, nullptr, &size)) || !size)
				return kPatchFailed;
			DWORD* bytecode = (DWORD*)malloc(size);
			if (!bytecode) return kPatchFailed;

			PatchResult result = kPatchFailed;
			void* disassembly = nullptr;
			void* assembled = nullptr;
			void* errors = nullptr;
			char* patched = nullptr;
			if (SUCCEEDED(getFunction(original, bytecode, &size))
				&& SUCCEEDED(s_disassemble(bytecode, FALSE, nullptr, &disassembly))) {
				bool alreadyPresent = false;
				patched = PatchDisassembly((const char*)BufferPointer(disassembly), alreadyPresent);
				if (alreadyPresent) result = kPatchAlreadyPresent;
				else if (patched) {
					HRESULT assembledResult = s_assemble(patched, (UInt32)strlen(patched),
						nullptr, nullptr, 0, &assembled, &errors);
					if (SUCCEEDED(assembledResult) && assembled) {
						if (void* device = GetDevice()) {
							HRESULT createResult = ((HRESULT(__stdcall*)(void*, const DWORD*, void**))
								ComVtbl(device)[91])(device,
								(const DWORD*)BufferPointer(assembled), &replacement);
							if (SUCCEEDED(createResult) && replacement) result = kPatchApplied;
						}
					}
					else if (errors)
						Log("grassshield: assemble failed for %s: %s", name,
							(const char*)BufferPointer(errors));
				}
				else Log("grassshield: pattern or temp-register conflict in %s", name);
			}
			if (patched) free(patched);
			ComRelease(errors);
			ComRelease(assembled);
			ComRelease(disassembly);
			free(bytecode);
			return result;
		}

		void* PatchCreatedShader(void* niShader, const char* filename)
		{
			if (!niShader || !IsGrassShader(filename) || !s_patchHealthy) return niShader;
			VertexShaderView* shader = (VertexShaderView*)niShader;
			void* replacement = nullptr;
			PatchResult result = BuildReplacement(shader->handle, filename, replacement);
			if (result == kPatchApplied) {
				void* original = shader->handle;
				shader->handle = replacement;
				ComRelease(original);
				++s_createdPatched;
			}
			else if (result == kPatchFailed) {
				++s_createdFailed;
				s_patchHealthy = false;
				Log("grassshield: %s failed; suppression disabled (%u patched, %u failed)",
					filename, s_createdPatched, s_createdFailed);
			}
			return niShader;
		}

		void* CallOriginal(CallDetour& detour, void* self, const char* path,
			void* macros, const char* version, const char* filename)
		{
			void* shader = ((CreateVertexShaderFn)detour.GetOverwrittenAddr())(
				self, path, macros, version, filename);
			return PatchCreatedShader(shader, filename);
		}

		void* __fastcall LowDetailHook(void* self, void*, const char* path,
			void* macros, const char* version, const char* filename)
		{
			return CallOriginal(s_lowDetailDetour, self, path, macros, version, filename);
		}

		void* __fastcall HighDetailHook(void* self, void*, const char* path,
			void* macros, const char* version, const char* filename)
		{
			return CallOriginal(s_highDetailDetour, self, path, macros, version, filename);
		}

		bool PatchCurrentShaders(UInt32& patchedCount)
		{
			patchedCount = 0;
			TallGrassView* shaderObject = *(TallGrassView**)kTallGrassShaderSingleton;
			if (!shaderObject) return true;
			VertexShaderView** slots = shaderObject->shaders;
			void* replacements[kGrassShaderCount] = {};
			PatchResult results[kGrassShaderCount] = {};
			for (UInt32 i = 0; i < kGrassShaderCount; ++i) {
				if (!slots[i] || !slots[i]->handle) {
					Log("grassshield: live grass shader %u is missing", i);
					for (void* replacement : replacements) ComRelease(replacement);
					return false;
				}
				char name[32];
				snprintf(name, sizeof(name), "live GRASS2[%u]", i);
				results[i] = BuildReplacement(slots[i]->handle, name, replacements[i]);
				if (results[i] == kPatchFailed) {
					for (void* replacement : replacements) ComRelease(replacement);
					return false;
				}
			}
			for (UInt32 i = 0; i < kGrassShaderCount; ++i) {
				if (results[i] != kPatchApplied) continue;
				void* original = slots[i]->handle;
				slots[i]->handle = replacements[i];
				ComRelease(original);
				++patchedCount;
			}
			return true;
		}

		Frame ReadFrame()
		{
			std::lock_guard<std::mutex> lock(s_frameMutex);
			return s_frame;
		}

		int __fastcall InstanceDataHook(TallGrassView* self, void*, NiGeometry* geometry, GrassPropertyView* property)
		{
			unsigned generation=s_generation.load();
			int result=((InstanceDataFn)s_instanceDetour.GetOverwrittenAddr())(self,geometry,property);
			if (!s_patchHealthy || generation!=s_generation.load() || !self || !geometry || !property) return result;
			auto instance=property->instance;
			if (!instance || !instance->source || !self->instances || self->instances==instance->source
				|| !instance->count || instance->count>instance->capacity || instance->capacity>self->capacity
				|| self->capacity>kMaxGrassInstances) return result;
			Frame frame=ReadFrame();
			if (!frame.count || frame.generation!=generation) return result;
			const GrassMask::Volume* candidates[GrassMask::kCapacity];
			unsigned candidateCount=0;
			auto bound=geometry->m_kWorldBound;
			for (unsigned j=0;j<frame.count;++j) {
				const auto& volume=frame.volumes[j];
				if (bound && std::isfinite(bound->radius) && bound->radius>0) {
					float distance=0;
					for (unsigned a=0;a<3;++a) {
						float coordinate=(&bound->center.x)[a];
						float gap=coordinate<volume.worldMinimum[a] ? volume.worldMinimum[a]-coordinate
							: coordinate>volume.worldMaximum[a] ? coordinate-volume.worldMaximum[a] : 0;
						distance+=gap*gap;
					}
					if (distance>bound->radius*bound->radius) continue;
				}
				candidates[candidateCount++]=&volume;
			}
			if (!candidateCount) return result;
			const auto& transform=geometry->m_transformWorld;
			if (!(transform.scale>0) || !std::isfinite(transform.scale)) return result;
			unsigned hidden=0;
			for (unsigned i=0;i<instance->count;++i) {
				auto& point=self->instances[i];
				if (!std::isfinite(point.w)) continue;
				NiVector3 world(transform.rotate.MultiplyVector(_mm_set_ps(0,point.z,point.y,point.x)));
				world.x=world.x*transform.scale+transform.translate.x;
				world.y=world.y*transform.scale+transform.translate.y;
				world.z=world.z*transform.scale+transform.translate.z;
				for (unsigned j=0;j<candidateCount;++j) {
					if (!GrassMask::Contains(*candidates[j],world)) continue;
					//reserved scale marks only the scratch instance; ordinary signed variation remains valid
					point.w=GrassMask::kHiddenScale;
					++hidden;
					break;
				}
			}
			++s_batches;
			s_hidden+=hidden;
			return result;
		}

		const GrassMask::Profile* Profile(UInt32 id)
		{
			for (const auto& profile : GrassMask::kProfiles)
				if (profile.low == VehiclePresentation::BaseLow(BuiltinVehicleLow(id))) return &profile;
			return nullptr;
		}

		TESObjectREFR* Resolve(UInt32 id)
		{
			auto form=LookupForm(id);
			auto ref=form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			return ref && !ref->IsDeleted() && !ref->GetDisabled() && ref->GetRefNiNode() ? ref : nullptr;
		}

		void Scan(const NiVector3& observer, UInt32 driven)
		{
			s_nearbyCount=0;
			UInt32 ids[128], after=0;
			unsigned count;
			do {
				count=OneBody::CopyHullRefsAfter(after,ids,_countof(ids));
				for (unsigned i=0;i<count;++i) {
					after=ids[i];
					auto ref=Resolve(after);
					auto profile=ref ? Profile(OneBody::ProfileFormForRef(ref)) : nullptr;
					if (!profile) continue;
					const auto& position=ref->GetRefNiNode()->WorldTranslate();
					float x=position.x-observer.x, y=position.y-observer.y, z=position.z-observer.z;
					float distance=x*x+y*y+z*z;
					if (!std::isfinite(distance) || distance>GrassMask::kRange*GrassMask::kRange) continue;
					if (after==driven) distance=-1;
					unsigned slot=0;
					while (slot<s_nearbyCount && s_nearby[slot].distance<=distance) ++slot;
					if (slot==GrassMask::kCapacity) continue;
					if (s_nearbyCount<GrassMask::kCapacity) ++s_nearbyCount;
					for (unsigned j=s_nearbyCount-1;j>slot;--j) s_nearby[j]=s_nearby[j-1];
					s_nearby[slot]={after,profile,distance};
				}
			} while (count==_countof(ids));
			s_scanOrigin=observer;
			s_lastVehicle=driven;
			s_scanWait=.5f;
		}

		bool MakeVolume(TESObjectREFR* ref, const GrassMask::Profile& profile, GrassMask::Volume& volume)
		{
			auto root=ref->GetRefNiNode();
			auto& transform=root->m_transformWorld;
			if (root->m_flags & NiAVObject::kNiFlag_Hidden) return false;
			if (!std::isfinite(transform.scale) || transform.scale<.01f || transform.scale>100 || transform.rotate.cr[2][2]<.35f) return false;
			if (!std::isfinite(transform.translate.x) || !std::isfinite(transform.translate.y)
				|| !std::isfinite(transform.translate.z)) return false;
			const float* values=transform.rotate;
			for (unsigned i=0;i<9;++i) if (!std::isfinite(values[i])) return false;
			NiTransform inverse;
			transform.GetInverse(inverse);
			for (unsigned a=0;a<3;++a) {
				for (unsigned b=0;b<3;++b) {
					volume.inverse[a][b]=inverse.rotate.cr[a][b]*inverse.scale;
					if (!std::isfinite(volume.inverse[a][b])) return false;
				}
				volume.inverse[a][3]=(&inverse.translate.x)[a];
				if (!std::isfinite(volume.inverse[a][3])) return false;
				volume.minimum[a]=profile.minimum[a]; volume.maximum[a]=profile.maximum[a];
				volume.worldMinimum[a]=(std::numeric_limits<float>::max)();
				volume.worldMaximum[a]=-(std::numeric_limits<float>::max)();
			}
			for (unsigned corner=0;corner<8;++corner) {
				NiVector3 point(transform.rotate.MultiplyVector(_mm_set_ps(0,
					corner&4 ? profile.maximum[2] : profile.minimum[2],
					corner&2 ? profile.maximum[1] : profile.minimum[1],
					corner&1 ? profile.maximum[0] : profile.minimum[0])));
				for (unsigned a=0;a<3;++a) {
					float coordinate=(&point.x)[a]*transform.scale+(&transform.translate.x)[a];
					if (!std::isfinite(coordinate)) return false;
					if (coordinate<volume.worldMinimum[a]) volume.worldMinimum[a]=coordinate;
					if (coordinate>volume.worldMaximum[a]) volume.worldMaximum[a]=coordinate;
				}
			}
			return true;
		}
	}

	bool Init()
	{
		if (s_installed) return true;
		if (GetModuleHandleA("NewVegasReloaded.dll") || GetModuleHandleA("VegasShaders.dll")
			|| GetModuleHandleA("nvr.dll") || GetModuleHandleA("TESReloaded.dll")) {
			Log("grassshield: NVR constant ownership detected, disabled");
			return false;
		}
		HMODULE d3dx = GetModuleHandleA("d3dx9_38.dll");
		if (!d3dx) {
			Log("grassshield: d3dx9_38.dll unavailable, disabled");
			return false;
		}
		s_assemble = (D3DXAssembleShaderFn)GetProcAddress(d3dx, "D3DXAssembleShader");
		s_disassemble = (D3DXDisassembleShaderFn)GetProcAddress(d3dx,
			"D3DXDisassembleShader");
		if (!s_assemble || !s_disassemble) {
			Log("grassshield: d3dx9 exports unavailable, disabled");
			return false;
		}

		if (!s_lowDetailDetour.ReplaceCall(kGrassLowDetailCall, (UInt32)LowDetailHook)) {
			Log("grassshield: low-detail shader call is not E8, disabled");
			return false;
		}
		if (!s_highDetailDetour.ReplaceCall(kGrassHighDetailCall, (UInt32)HighDetailHook)) {
			WriteRelCall(kGrassLowDetailCall, s_lowDetailDetour.GetOverwrittenAddr());
			Log("grassshield: high-detail shader call is not E8, disabled");
			return false;
		}
		if (!s_instanceDetour.ReplaceCall(kInstanceDataCall,(UInt32)InstanceDataHook)) {
			WriteRelCall(kGrassHighDetailCall,s_highDetailDetour.GetOverwrittenAddr());
			WriteRelCall(kGrassLowDetailCall,s_lowDetailDetour.GetOverwrittenAddr());
			Log("grassshield: instance-copy call is not E8, disabled");
			return false;
		}

		s_patchHealthy = true;
		UInt32 currentPatched = 0;
		if (!PatchCurrentShaders(currentPatched)) {
			s_patchHealthy = false;
			WriteRelCall(kInstanceDataCall,s_instanceDetour.GetOverwrittenAddr());
			WriteRelCall(kGrassHighDetailCall, s_highDetailDetour.GetOverwrittenAddr());
			WriteRelCall(kGrassLowDetailCall, s_lowDetailDetour.GetOverwrittenAddr());
			Log("grassshield: live shader set rejected transactionally, disabled");
			return false;
		}
		s_installed = true;
		Log("grassshield: fleet mask installed, %u profiles, %u nearby cars, live shaders %u/%u",
			(unsigned)_countof(GrassMask::kProfiles),GrassMask::kCapacity,currentPatched,kGrassShaderCount);
		return true;
	}

	void Update()
	{
		auto player=PlayerCharacter::GetSingleton();
		if (!player) { Reset(); return; }
		float dt=TimeGlobal::Get()->secondsPassed;
		if (!std::isfinite(dt) || dt<0) dt=0;
		if (dt>.1f) dt=.1f;
		s_scanWait-=dt; s_logWait-=dt;
		UInt32 driven=GetPlayerVehicle();
		float x=player->position.x-s_scanOrigin.x, y=player->position.y-s_scanOrigin.y, z=player->position.z-s_scanOrigin.z;
		if (s_scanWait<=0 || driven!=s_lastVehicle || x*x+y*y+z*z>512*512)
			Scan(player->position,driven);
		Frame frame;
		frame.generation=s_generation.load();
		for (unsigned i=0;i<s_nearbyCount;++i) {
			auto ref=Resolve(s_nearby[i].id);
			if (!ref || OneBody::Health(ref->refID)<=0
				|| Profile(OneBody::ProfileFormForRef(ref))!=s_nearby[i].profile) continue;
			if (MakeVolume(ref,*s_nearby[i].profile,frame.volumes[frame.count])) ++frame.count;
		}
		{
			std::lock_guard<std::mutex> lock(s_frameMutex);
			s_frame=frame;
		}
		if (s_logWait<=0 || frame.count!=s_lastCount) {
			unsigned batches=s_batches.exchange(0), hidden=s_hidden.exchange(0);
			if (s_installed && (frame.count || s_lastCount || hidden))
				Log("grassshield: nearby %u driving %08X batches %u hidden instances %u",frame.count,driven,batches,hidden);
			s_lastCount=frame.count; s_logWait=10;
		}
	}

	unsigned CopyVolumes(GrassMask::Volume* volumes, unsigned capacity)
	{
		if (!volumes || !capacity) return 0;
		Frame frame=ReadFrame();
		if (frame.generation!=s_generation.load()) return 0;
		unsigned count=frame.count<capacity ? frame.count : capacity;
		for (unsigned i=0;i<count;++i) volumes[i]=frame.volumes[i];
		return count;
	}

	bool FitVolume(unsigned refID, const GrassMask::Profile& profile, GrassMask::Volume& volume)
	{
		auto ref=Resolve(refID);
		if (!ref || OneBody::Health(refID)<=0) return false;
		auto selected=Profile(OneBody::ProfileFormForRef(ref));
		return selected && selected->low==profile.low && MakeVolume(ref,profile,volume);
	}

	unsigned CopyFittedVolumes(const GrassMask::Profile& profile, GrassMask::Volume* volumes, unsigned capacity)
	{
		if (!volumes || !capacity) return 0;
		unsigned count=0;
		//main-thread consumers reuse discovery but fit their own volume to the current native transform
		for (unsigned i=0;i<s_nearbyCount && count<capacity;++i) {
			auto selected=s_nearby[i].profile;
			if (!selected || selected->low!=profile.low) continue;
			auto ref=Resolve(s_nearby[i].id);
			if (!ref || OneBody::Health(ref->refID)<=0
				|| Profile(OneBody::ProfileFormForRef(ref))!=selected) continue;
			if (MakeVolume(ref,profile,volumes[count])) ++count;
		}
		return count;
	}

	void Reset()
	{
		++s_generation;
		s_nearbyCount=0; s_scanWait=0; s_lastVehicle=0; s_lastCount=~0u;
		s_logWait=0; s_batches=0; s_hidden=0;
		std::lock_guard<std::mutex> lock(s_frameMutex);
		s_frame={};
	}
}
