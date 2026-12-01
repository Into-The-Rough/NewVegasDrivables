#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "ViewAudit.h"
#include "RideApi.h"
#include "ReferenceMoveApi.h"
#include "SpawnRetirement.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "CameraTransitionApi.h"
#include "camera/RiderFirstPerson.h"
#include "camera/DrivingCameraMotion.h"
#include "Log.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace Drivables
{
	extern NiVector3 s_lastCameraWorld;
	extern bool s_lastCameraValid;
}

namespace Drivables::ViewAudit
{
	constexpr UInt32 kXMarker = 0x3B;
	constexpr UInt32 kAddr_ScreenShot = 0x878860;		//cdecl(const char* path), null auto-names ScreenShotN
	constexpr float kSpawnAhead = 1200.0f;
	constexpr float kPi = 3.14159265f;

	struct View { const char* name; float yaw, pitch; };
	//pitch is positive down, yaw turns right from the ride's heading
	static const View kViews[] = {
		{ "front", 0.0f, 0.0f },
		{ "dash", 0.0f, 0.35f },
		{ "left", -1.22f, 0.0f },
		{ "right", 1.22f, 0.0f },
		{ "back", kPi, 0.0f },
	};
	constexpr unsigned kViewCount = sizeof(kViews) / sizeof(kViews[0]);

	enum class Step { Idle, Arming, Spawn, Settle, Mount, Mounting, FirstPerson, Aim, Shoot, Collect, Dismount, Cleanup, Done };

	static NVSEConsoleInterface* s_console = nullptr;
	static bool s_enabled = false, s_quit = false;
	static std::vector<std::string> s_only;
	static std::vector<UInt32> s_queue;
	static Step s_step = Step::Idle;
	static unsigned s_index = 0, s_view = 0, s_shots = 0, s_skipped = 0, s_povRetries = 0;
	static UInt32 s_marker = 0, s_vehicle = 0;
	static float s_heading = 0;
	static DWORD s_stepStart = 0, s_shotTime = 0;
	static char s_gameRoot[MAX_PATH] = {}, s_outDir[MAX_PATH] = {};

	static TESObjectREFR* Ref(UInt32 id) { return id ? (TESObjectREFR*)LookupForm(id) : nullptr; }
	static DWORD Elapsed() { return GetTickCount() - s_stepStart; }
	static void Go(Step step) { s_step = step; s_stepStart = GetTickCount(); }

	static const char* SectionFor(UInt32 base)
	{
		for (const auto& entry : VehicleProfiles::Entries())
			if (entry.formID == base) return entry.section;
		return "";
	}

	static bool Selected(const VehicleProfiles::Entry& entry)
	{
		//boats seat the driver at the stern, a cabin view cannot apply
		if (entry.cfg.livingMount || entry.cfg.boat || !LookupForm(entry.formID)) return false;
		if (s_only.empty()) return true;
		for (const auto& name : s_only)
			if (!_stricmp(name.c_str(), entry.section)) return true;
		return false;
	}

	static void ReadSettings()
	{
		DWORD length = GetModuleFileNameA(nullptr, s_gameRoot, sizeof(s_gameRoot));
		if (!length || length >= sizeof(s_gameRoot)) { s_gameRoot[0] = 0; return; }
		if (char* slash = strrchr(s_gameRoot, '\\')) *slash = 0;
		char path[MAX_PATH + 40], user[MAX_PATH + 40], only[512] = {}, fallback[512] = {};
		_snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables.ini", s_gameRoot);
		_snprintf_s(user, sizeof(user), _TRUNCATE, "%s\\Data\\config\\NewVegasDrivables_user.ini", s_gameRoot);
		s_enabled = GetPrivateProfileIntA("Advanced", "bViewAudit",
			GetPrivateProfileIntA("Advanced", "bViewAudit", 0, path), user) != 0;
		s_quit = GetPrivateProfileIntA("Advanced", "bViewAuditQuit",
			GetPrivateProfileIntA("Advanced", "bViewAuditQuit", 0, path), user) != 0;
		GetPrivateProfileStringA("Advanced", "sViewAuditOnly", "", fallback, sizeof(fallback), path);
		GetPrivateProfileStringA("Advanced", "sViewAuditOnly", fallback, only, sizeof(only), user);
		s_only.clear();
		for (char* token = strtok(only, ", "); token; token = strtok(nullptr, ", ")) s_only.emplace_back(token);
		_snprintf_s(s_outDir, sizeof(s_outDir), _TRUNCATE, "%s\\DrivablesCaptures\\viewaudit", s_gameRoot);
	}

	void Init(const NVSEInterface* nvse)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (nvse) s_console = (NVSEConsoleInterface*)nvse->QueryInterface(kInterface_Console);
	}

	bool Active() { return s_step != Step::Idle && s_step != Step::Done; }

	void OnPostLoad()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		ReadSettings();
		s_step = Step::Idle;
		if (!s_enabled) return;
		s_queue.clear();
		for (const auto& entry : VehicleProfiles::Entries())
			if (Selected(entry)) s_queue.push_back(entry.formID);
		s_index = s_view = s_shots = s_skipped = 0;
		s_marker = s_vehicle = 0;
		CreateDirectoryA((std::string(s_gameRoot) + "\\DrivablesCaptures").c_str(), nullptr);
		CreateDirectoryA(s_outDir, nullptr);
		Log("view audit: armed, %u vehicles, output %s", (UInt32)s_queue.size(), s_outDir);
		Go(Step::Arming);
	}

	static bool Playing()
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		return ui && ui->currentMode == 1 && pc && pc->parentCell && !pc->GetDead();
	}

	static bool PlaceMarker(PlayerCharacter* pc)
	{
		TESObjectREFR* marker = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float))
			kAddr_PlaceAtMe)(pc, LookupForm(kXMarker), 1, 0, 0, 0);
		if (!marker) return false;
		s_heading = pc->rotation.z;
		MoveToRef(marker, pc, sinf(s_heading) * kSpawnAhead, cosf(s_heading) * kSpawnAhead, 0);
		SetAngleZ(marker, 0, 0, s_heading);
		s_marker = marker->refID;
		return true;
	}

	static void ReturnPlayer(PlayerCharacter* pc)
	{
		TESObjectREFR* marker = Ref(s_marker);
		if (pc && marker)
			MoveToRef(pc, marker, -sinf(s_heading) * kSpawnAhead, -cosf(s_heading) * kSpawnAhead, 0);
		if (pc) SetAngleZ(pc, 0, 0, s_heading);
	}

	static bool LocalPoint(TESObjectREFR* vehicle, const NiVector3& world, NiVector3& local)
	{
		NiNode* root = vehicle ? vehicle->GetRefNiNode() : nullptr;
		if (!root) return false;
		NiTransform& frame = root->m_transformWorld;
		if (!std::isfinite(frame.scale) || std::fabs(frame.scale) <= 0.0001f) return false;
		NiTransform inverse;
		frame.GetInverse(inverse);
		local.SetPS((inverse.rotate * world.PS()) * _mm_set_ps1(inverse.scale) + inverse.translate.PS());
		return std::isfinite(local.x) && std::isfinite(local.y) && std::isfinite(local.z);
	}

	static void Hold(PlayerCharacter* pc)
	{
		const View& view = kViews[s_view];
		SetAngleZ(pc, view.pitch, 0, s_heading + view.yaw);
		DrivingCameraMotion::HoldLook();
	}

	//the screenshot hook may write png or jpeg, the newest ScreenShot file after the shot is ours
	static bool CollectShot(char* outName, size_t outSize)
	{
		char pattern[MAX_PATH + 20];
		_snprintf_s(pattern, sizeof(pattern), _TRUNCATE, "%s\\ScreenShot*.*", s_gameRoot);
		WIN32_FIND_DATAA data;
		HANDLE find = FindFirstFileA(pattern, &data);
		if (find == INVALID_HANDLE_VALUE) return false;
		FILETIME newest = {};
		char name[MAX_PATH] = {};
		do {
			if (CompareFileTime(&data.ftLastWriteTime, &newest) > 0) {
				newest = data.ftLastWriteTime;
				strcpy_s(name, data.cFileName);
			}
		} while (FindNextFileA(find, &data));
		FindClose(find);
		ULARGE_INTEGER written{ { newest.dwLowDateTime, newest.dwHighDateTime } };
		FILETIME now;
		GetSystemTimeAsFileTime(&now);
		ULARGE_INTEGER current{ { now.dwLowDateTime, now.dwHighDateTime } };
		if (!name[0] || current.QuadPart - written.QuadPart > 50000000ull) return false;
		const char* ext = strrchr(name, '.');
		TESObjectREFR* vehicle = Ref(s_vehicle);
		UInt32 base = vehicle && vehicle->baseForm ? vehicle->baseForm->refID : 0;
		char section[96];
		strcpy_s(section, SectionFor(base));
		for (char* c = section; *c; ++c) if (strchr("\\/:*?\"<>|", *c)) *c = '-';
		_snprintf_s(outName, outSize, _TRUNCATE, "%03u_%s_%s%s", s_index, section, kViews[s_view].name, ext ? ext : "");
		char from[MAX_PATH * 2], to[MAX_PATH * 2];
		_snprintf_s(from, sizeof(from), _TRUNCATE, "%s\\%s", s_gameRoot, name);
		_snprintf_s(to, sizeof(to), _TRUNCATE, "%s\\%s", s_outDir, outName);
		return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
	}

	static void LogShot(PlayerCharacter* pc, const char* file)
	{
		TESObjectREFR* vehicle = Ref(s_vehicle);
		TESForm* base = vehicle ? vehicle->baseForm : nullptr;
		NiVector3 eye, eyeLocal = {}, camLocal = {};
		bool anchor = RiderFirstPerson::CameraPosition(pc, eye) && LocalPoint(vehicle, eye, eyeLocal);
		bool camera = s_lastCameraValid && LocalPoint(vehicle, s_lastCameraWorld, camLocal);
		NiNode* root = vehicle ? vehicle->GetRefNiNode() : nullptr;
		Log("view audit: shot %u veh %08X base %08X section %s view %s file %s model %s anchor %u eye %.1f/%.1f/%.1f camera %u %.1f/%.1f/%.1f scale %.3f pov %u",
			s_shots, s_vehicle, base ? base->refID : 0, SectionFor(base ? base->refID : 0), kViews[s_view].name,
			file, base ? base->GetModelPath() : "", anchor ? 1u : 0u, eyeLocal.x, eyeLocal.y, eyeLocal.z,
			camera ? 1u : 0u, camLocal.x, camLocal.y, camLocal.z, root ? root->m_transformWorld.scale : 0.0f,
			pc->IsThirdPerson() ? 3u : 1u);
	}

	static void Skip(const char* reason)
	{
		TESObjectREFR* vehicle = Ref(s_vehicle);
		Log("view audit: skipped %s (%s)", SectionFor(s_index < s_queue.size() ? s_queue[s_index] : 0), reason);
		++s_skipped;
		if (GetPlayerVehicle()) { DismountPlayer(); Go(Step::Dismount); return; }
		if (vehicle) SafeDeleteSpawnedRef(vehicle);
		s_vehicle = 0;
		ReturnPlayer(PlayerCharacter::GetSingleton());
		Go(Step::Cleanup);
	}

	static void Finish()
	{
		if (TESObjectREFR* marker = Ref(s_marker)) SafeDeleteSpawnedRef(marker);
		s_marker = 0;
		Log("view audit: done, %u vehicles, %u shots, %u skipped", (UInt32)s_queue.size(), s_shots, s_skipped);
		Go(Step::Done);
		if (s_quit && s_console && s_console->RunScriptLine) s_console->RunScriptLine("qqq", nullptr);
	}

	void Update()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (s_step == Step::Idle || s_step == Step::Done || !Playing()) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		switch (s_step) {
		case Step::Arming:
			if (Elapsed() < 3000) break;
			if (!PlaceMarker(pc)) { Log("view audit: no marker, stopped"); Go(Step::Done); break; }
			Go(Step::Spawn);
			break;
		case Step::Spawn:
			if (s_index >= s_queue.size()) { Finish(); break; }
			s_vehicle = SpawnVehicle(s_queue[s_index], Ref(s_marker));
			if (!s_vehicle) { Skip("spawn refused"); break; }
			Go(Step::Settle);
			break;
		case Step::Settle:
			if (Elapsed() < 1500) break;
			if (!Ref(s_vehicle) || !Ref(s_vehicle)->GetRefNiNode()) { Skip("no 3d"); break; }
			Go(Step::Mount);
			break;
		case Step::Mount:
			if (MountPlayerOn(s_vehicle)) Go(Step::Mounting);
			else if (Elapsed() > 3000) Skip("mount refused");
			break;
		case Step::Mounting:
			if (GetPlayerVehicle() == s_vehicle && !s_cameraTransition.active && Elapsed() > 1500) {
				pc->ToggleFirstPerson(true);
				Go(Step::FirstPerson);
			}
			else if (Elapsed() > 15000) Skip("mount never settled");
			break;
		case Step::FirstPerson:
			if (GetPlayerVehicle() != s_vehicle) { Skip("ride ended"); break; }
			if (Elapsed() < 2000) break;
			s_view = 0;
			s_povRetries = 0;
			Go(Step::Aim);
			break;
		case Step::Aim:
			if (GetPlayerVehicle() != s_vehicle) { Skip("ride ended"); break; }
			if ((pc->IsThirdPerson() || pc->byte64C) && s_povRetries < 3) {
				++s_povRetries;
				Log("view audit: %s view found in third person, switching back", kViews[s_view].name);
				pc->ToggleFirstPerson(true);
				Go(Step::Aim);
				break;
			}
			Hold(pc);
			if (Elapsed() < 700) break;
			s_shotTime = GetTickCount();
			((int(__cdecl*)(const char*))kAddr_ScreenShot)(nullptr);
			Go(Step::Shoot);
			break;
		case Step::Shoot:
			Hold(pc);
			if (Elapsed() < 300) break;
			Go(Step::Collect);
			break;
		case Step::Collect: {
			Hold(pc);
			char file[MAX_PATH] = {};
			bool moved = CollectShot(file, sizeof(file));
			if (!moved && Elapsed() < 2000) break;
			LogShot(pc, moved ? file : "missing");
			++s_shots;
			s_povRetries = 0;
			if (++s_view < kViewCount) { Go(Step::Aim); break; }
			DismountPlayer();
			Go(Step::Dismount);
			break;
		}
		case Step::Dismount:
			if (!GetPlayerVehicle() && Elapsed() > 1000) {
				if (TESObjectREFR* vehicle = Ref(s_vehicle)) SafeDeleteSpawnedRef(vehicle);
				s_vehicle = 0;
				ReturnPlayer(pc);
				Go(Step::Cleanup);
			}
			else if (Elapsed() > 15000) { Log("view audit: dismount stuck, stopped"); Finish(); }
			break;
		case Step::Cleanup:
			if (Elapsed() < 1500) break;
			++s_index;
			Go(Step::Spawn);
			break;
		default: break;
		}
	}
}
