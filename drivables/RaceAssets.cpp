#ifndef RACE_ASSETS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include <Windows.h>
#endif
#include "RaceAssets.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace Drivables::RaceAssets
{
	constexpr unsigned kVanillaFinish = 0x00171F02, kCopyFinishRef = 0x00241FC3;
	constexpr unsigned kFinishBase = 0x00000C69, kPollFrames = 30;
	constexpr const char* kFolder = "drivables\\race\\salvage\\";
	//the gate statics are found by editor id, the generators renumber forms on every rebuild
	struct Asset { const char* edid; const char* source; const char* model; };
	static const Asset s_assets[] = {
		{"NCSRaceAmber","Drivables\\NukaColaSpeedway\\Race\\amber.nif","gate_900_amber.nif"},
		{"NCSRaceGreen","Drivables\\NukaColaSpeedway\\Race\\green.nif","gate_900_green.nif"},
		{"NCSRaceFinish","Drivables\\NukaColaSpeedway\\Race\\finish.nif","finish_900.nif"},
		{"IVCopyRaceAmber","drivables\\ivanpah_buggy\\amber.nif","gate_400_amber.nif"},
		{"IVCopyRaceGreen","drivables\\ivanpah_buggy\\green.nif","gate_400_green.nif"},
		{"MCCRaceAmber","Drivables\\MojaveCycleCircuit\\Race\\amber.nif","gate_440_amber.nif"},
		{"MCCRaceGreen","Drivables\\MojaveCycleCircuit\\Race\\green.nif","gate_440_green.nif"},
		{"MCCRaceFinish","Drivables\\MojaveCycleCircuit\\Race\\finish.nif","finish_440.nif"},
		{"MOVRaceAmber","Drivables\\MojaveOval\\Race\\amber.nif","gate_900_amber.nif"},
		{"MOVRaceGreen","Drivables\\MojaveOval\\Race\\green.nif","gate_900_green.nif"},
		{"MOVRaceFinish","Drivables\\MojaveOval\\Race\\finish.nif","finish_900.nif"},
		{"DrvRepconnArenaAmber","drivables\\repconn_arena\\amber.nif","gate_400_amber.nif"},
		{"DrvRepconnArenaGreen","drivables\\repconn_arena\\green.nif","gate_400_green.nif"},
		{"DrvRepconnArenaFinish","drivables\\repconn_arena\\finish.nif","finish_440.nif"}
	};

	static unsigned s_finishRef = 0, s_finishBase = 0, s_frames = kPollFrames, s_generation = 0;
	static bool s_busy = false, s_initialized = false;
	//0x483A00 is the engine's editor id lookup over the global name map, cdecl(const char*), null when unknown
	static TESForm* FormByEditorID(const char* edid) { return CdeclCall<TESForm*>(0x483A00, edid); }

	static unsigned Resolve(const char* name, unsigned low)
	{
		auto data = DataHandler::GetSingleton();
		//lookupmodbyname needs jip's unlinked string hash; use the sdk's bounded loaded-mod accessors.
		if (data) for (unsigned i=0; i<data->GetActiveModCount(); ++i)
			if (!_stricmp(data->GetNthModName(i), name)) return (i<<24)|low;
		return 0;
	}

	static TESObjectSTAT* Static(unsigned id)
	{
		auto form = id ? LookupForm(id) : nullptr;
		return form && form->typeID == kFormType_TESObjectSTAT ? (TESObjectSTAT*)form : nullptr;
	}

	static bool Exists(const char* folder, const char* relative)
	{
		char path[MAX_PATH];
		if (sprintf_s(path,"%sData\\%s",folder,relative)<0) return false;
		DWORD flags = GetFileAttributesA(path);
		return flags != INVALID_FILE_ATTRIBUTES && !(flags & FILE_ATTRIBUTE_DIRECTORY);
	}

	void Init()
	{
		if (s_initialized) return;
		s_initialized = true;
		char folder[MAX_PATH], path[MAX_PATH];
		DWORD length = GetModuleFileNameA(nullptr,folder,sizeof(folder));
		if (!length || length >= sizeof(folder)) return;
		char* slash = std::strrchr(folder,'\\');
		if (!slash) return;
		slash[1] = 0;
		sprintf_s(path,"%sData\\config\\DrivablesRaceAssets.ini",folder);
		if (!GetPrivateProfileIntA("Visuals","bHighwaySalvage",1,path)) {
			Log("race assets: highway salvage disabled"); return;
		}
		for (const auto& asset : s_assets) {
			sprintf_s(path,"meshes\\%s%s",kFolder,asset.model);
			if (!Exists(folder,path)) { Log("race assets: missing %s; kept original kit",path); return; }
		}
		for (const char* file : {"meshes\\drivables\\race\\salvage\\finish_copy.nif",
			"textures\\drivables\\race\\salvage\\salvage_d.dds","textures\\drivables\\race\\salvage\\salvage_n.dds"})
			if (!Exists(folder,file)) { Log("race assets: missing %s; kept original kit",file); return; }
		unsigned changed = 0;
		for (const auto& asset : s_assets) {
			TESForm* form = FormByEditorID(asset.edid);
			auto base = form && form->typeID == kFormType_TESObjectSTAT ? (TESObjectSTAT*)form : nullptr;
			unsigned id = base ? base->refID : 0;
			if (!base) continue;
			const char* current = base->model.GetModelPath();
			if (!current || _stricmp(current,asset.source)) {
				Log("race assets: kept custom model on %08X",id); continue;
			}
			sprintf_s(path,"%s%s",kFolder,asset.model);
			//stat model +0x30; setter vtable +0x18 is 0x489100, copies the path into the engine string.
			base->model.SetModelPath(path);
			++changed;
		}
		unsigned finish = Resolve("New Vegas Drivables.esm", kFinishBase);
		auto base = Static(finish);
		if (base && !_stricmp(base->model.GetModelPath(),"drivables\\race\\salvage\\finish_copy.nif")) {
			s_finishBase = finish;
			s_finishRef = Resolve("New Vegas Drivables.esm", kCopyFinishRef);
		}
		Log("race assets: %u course models selected; copy finish %08X -> %08X",changed,s_finishRef,s_finishBase);
	}

	void Reset() { ++s_generation; s_frames = kPollFrames; }

	static TESObjectREFR* Finish()
	{
		auto form = s_finishRef ? LookupForm(s_finishRef) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->baseForm && ref->baseForm->refID == kVanillaFinish && ref->parentCell
			&& !ref->IsDeleted() && !ref->GetDisabled() ? ref : nullptr;
	}

	void Update()
	{
		if (!s_finishRef || !s_finishBase || s_busy || ++s_frames < kPollFrames) return;
		s_frames = 0;
		struct Guard { Guard() { s_busy=true; } ~Guard() { s_busy=false; } } guard;
		unsigned generation = s_generation;
		auto ref = Finish();
		if (!ref || !ref->GetRefNiNode() || !ModelLoader::GetSingleton()) return;
		auto vanilla = Static(kVanillaFinish);
		if (!vanilla || _stricmp(vanilla->model.GetModelPath(),"clutter\\trackFlag.NIF")) return;
		if (!Static(s_finishBase)) return;
		ref = Finish();
		if (generation != s_generation || !ref || !ref->GetRefNiNode()) return;
		unsigned cell = ref->parentCell->refID;
		//release the old model under its old base; set3d +0x1cc -> 0x5702e0 also removes its native collision.
		ref->Set3D(nullptr,true);
		ref = Finish();
		if (generation != s_generation || !ref || ref->parentCell->refID != cell || ref->GetRefNiNode()) return;
		auto base = Static(s_finishBase);
		auto loader = ModelLoader::GetSingleton();
		if (!base || !loader) return;
		//no engine base setter exists for stat refs; jip setbaseform uses this field, with 3d rebuilt separately.
		ref->baseForm = base;
		Log("race assets: refreshed copied finish %08X",s_finishRef);
		loader->QueueReference(ref);
	}
}
