#include "VehicleSettingsIdentity.h"
#include "UserConfigFile.h"
#include "CamTrim.h"
#include "ConfigMenu.h"
#include "Racing.h"
#include "Log.h"
#include "HorseLook.h"
#include "MountInput.h"
#include "PlayerSeat.h"
#include "RideControls.h"
#include "RideMischief.h"
#include "../camera/RideViews.h"

#include "../nvse/GameAPI.h"
#include "../nvse/GameObjects.h"
#include "../nvse/nvse/SafeWrite.h"
#include "../internal/xinput.h"

#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>

namespace Drivables { void InjectMountApproachInput(UInt8* inputBase); }

namespace Drivables { bool KeyHeld(UInt32 scancode); }
namespace Drivables { const char* PromptForSection(const char* section); }

//per-vehicle camera trims edited live while riding, persisted to a
//machine-owned user ini so shipped profile defaults stay untouched

namespace Drivables::CamTrim
{
	using Trim = VehicleSettingsIdentity::CameraTrim;

	static std::map<std::string, Trim> s_trims;
	static bool s_loaded = false;
	static std::string s_section;
	static Trim* s_cur = nullptr;
	static bool s_edit = false;
	static bool s_dirty = false;
	static float s_chordHold = 0;
	static bool s_chordFired = false;
	static bool s_prevKbToggle = false;
	static bool s_prevReset = false;
	static char s_msg[160];

	static const RideControls::Action kEditActions[6] = {
		RideControls::Action::TrimToggle, RideControls::Action::TrimUp, RideControls::Action::TrimDown,
		RideControls::Action::TrimIn, RideControls::Action::TrimOut, RideControls::Action::TrimReset };
	static UInt8 s_editKeys[6];
	constexpr UInt16 kSuppressPadMask = 0x80CF;	//dpad + stick clicks + Y
	static CallDetour s_pollDetour;
	static CallDetour s_playerIdleDetour;
	static CallDetour s_fightingControlDetour;
	static bool s_hookLive = false;
	static bool s_suppress = false;
	static UInt8 s_snapKeys[6];
	static UInt16 s_snapPad = 0;

	//0x941f18 = playercharacter::update fighting gate (0x5a03f0(8)), keeps alarms/pursuit live (0x8ecf78, 0x91815d)
	static bool __fastcall PlayerFightingControlHook(void* player, void*, UInt32 flag)
	{
		if (MountInput::Active() && player == PlayerCharacter::GetSingleton()) return true;
		return ((bool(__thiscall*)(void*, UInt32))s_fightingControlDetour.GetOverwrittenAddr())(player, flag);
	}

	//0x86e760 = main::onidle_updateplayer call, clear script wheel writes before 0x86f39e polls
	static void __fastcall PlayerIdleUpdateHook(void* main, void* edx)
	{
		OSInputGlobals* input = *(OSInputGlobals**)0x11F35CC;
		RideControls::SuppressWheel(input);
		PlayerSeat::SuppressWheel(input);
		((void(__thiscall*)(void*))s_playerIdleDetour.GetOverwrittenAddr())(main);
	}

	//runs after every engine device poll: snapshot the edit keys for our own
	//reads, then zero them from the stored states so the game and other mods
	//never see them while edit mode is on. curr AND last both cleared, and the
	//pad prev copy at 0x11F35B8 masked with the live one
	static void __fastcall PollDevicesHook(void* input, void* edx)
	{
		((void(__thiscall*)(void*))s_pollDetour.GetOverwrittenAddr())(input);
		RideControls::Capture(*(OSInputGlobals**)0x11F35CC);
		ConfigMenu::UpdateInput();
		HorseLook::CaptureInput();
		if (HorseLook::state.TakeDrop()) Log("mount: view tap dropped, the view moved %.2f rad or more while held", HorseLook::kTapLookTolerance);
		Racing::CaptureFinishInput();
		UInt8* base = *(UInt8**)0x11F35CC;
		Drivables::InjectMountApproachInput(base);
		volatile XINPUT_GAMEPAD_EX* pad = (volatile XINPUT_GAMEPAD_EX*)0x11F35A8;
		if (!base) { MountInput::CaptureInput(); return; }
		UInt8* curr = base + 0x18F8;
		UInt8* last = base + 0x19F8;
		for (UInt32 i = 0; i < 6; i++) {
			s_editKeys[i] = RideControls::KeyFor(kEditActions[i]);
			s_snapKeys[i] = s_editKeys[i] ? curr[s_editKeys[i]] : 0;
		}
		s_snapPad = RideControls::RawPad()->wButtons;
		if (s_suppress) {
			for (UInt32 i = 0; i < 6; i++) if (s_editKeys[i]) { curr[s_editKeys[i]] = 0; last[s_editKeys[i]] = 0; }
			pad->wButtons &= ~kSuppressPadMask;
			((volatile XINPUT_GAMEPAD_EX*)0x11F35B8)->wButtons &= ~kSuppressPadMask;
		}
		MountInput::CaptureInput();
		RideMischief::FilterInput((OSInputGlobals*)base);
		RideControls::Suppress((OSInputGlobals*)base);
		PlayerSeat::Withhold((OSInputGlobals*)base);
	}

	void InstallHook()
	{
		s_hookLive = *(UInt8*)0x86F39E == 0xE8
			&& s_pollDetour.ReplaceCall(0x86F39E, (UInt32)PollDevicesHook);
		bool idleLive = s_playerIdleDetour.ReplaceCall(0x86E760, (UInt32)PlayerIdleUpdateHook);
		bool fightLive = s_fightingControlDetour.ReplaceCall(0x941F18, (UInt32)PlayerFightingControlHook);
		Log("camtrim: input poll hook %u player idle hook %u fighting control hook %u installed",
			s_hookLive ? 1u : 0u, idleLive ? 1u : 0u, fightLive ? 1u : 0u);
	}

	bool InputHookLive() { return s_hookLive; }

	static void KeyName(UInt32 index, char (&out)[32])
	{
		UInt32 scan = s_editKeys[index];
		LONG code = (LONG)((scan & 0x7F) << 16) | ((scan & 0x80) ? (1 << 24) : 0);
		if (!scan || !GetKeyNameTextA(code, out, sizeof(out))) strcpy_s(out, scan ? "?" : "unbound");
	}

	static bool EditKey(UInt32 index)
	{
		return s_hookLive ? s_snapKeys[index] != 0 : RideControls::KeyboardHeld(kEditActions[index]);
	}

	static void UserIniPath(char* out, size_t size)
	{
		GetModuleFileNameA(nullptr, out, (DWORD)size);
		char* slash = strrchr(out, '\\');
		if (slash) *slash = '\0';
		strcat_s(out, size, "\\Data\\config\\NewVegasDrivables_user.ini");
	}

	static void EnsureLoaded()
	{
		if (s_loaded) return;
		s_loaded = true;
		char path[MAX_PATH];
		UserIniPath(path, sizeof(path));
		std::ifstream file(path);
		if (!file.is_open()) return;
		std::string line, section;
		while (std::getline(file, line)) {
			size_t a = line.find_first_not_of(" \t\r");
			if (a == std::string::npos || line[a] == ';') continue;
			if (line[a] == '[') {
				size_t close = line.find(']', a);
				section = close == std::string::npos ? "" : line.substr(a + 1, close - a - 1);
				continue;
			}
			size_t eq = line.find('=', a);
			if (eq == std::string::npos || section.empty()) continue;
			std::string key = line.substr(a, eq - a);
			float value = (float)atof(line.c_str() + eq + 1);
			if (key == "fCamHeightTrim") { s_trims[section].height = value; s_trims[section].heightSet = true; }
			else if (key == "fCamDistTrim") { s_trims[section].dist = value; s_trims[section].distSet = true; }
		}
		VehicleSettingsIdentity::MigrateCameraTrims(s_trims);
		Log("camtrim: %u vehicle trims loaded", (UInt32)s_trims.size());
	}

	static void Save()
	{
		char path[MAX_PATH];
		UserIniPath(path, sizeof(path));
		const std::string temporary = std::string(path) + ".tmp";
		std::ofstream file(temporary, std::ios::trunc);
		if (!file.is_open()) {
			Log("camtrim: cannot write %s", path);
			return;
		}
		file << ";written by New Vegas Drivables camera edit, safe to delete\n";
		UInt32 count = 0;
		for (auto& t : s_trims) {
			if (t.second.height == 0 && t.second.dist == 0) continue;
			const char* name = PromptForSection(t.first.c_str());
			char block[384];
			snprintf(block, sizeof(block), "%s%s%s[%s]\nfCamHeightTrim=%.1f\nfCamDistTrim=%.1f\n",
				name[0] ? ";" : "", name, name[0] ? "\n" : "",
				t.first.c_str(), t.second.height, t.second.dist);
			file << block;
			count++;
		}
		file.flush();
		const bool wrote = file.good();
		file.close();
		if (!wrote || !UserConfigFile::Replace(temporary.c_str(), path)) {
			DeleteFileA(temporary.c_str());
			return;
		}
		s_dirty = false;
		Log("camtrim: %u vehicle trims saved", count);
	}

	void BeginDrive(const char* section)
	{
		EnsureLoaded();
		s_section = section ? section : "";
		s_cur = s_section.empty() ? nullptr : &s_trims[s_section];
		s_edit = false;
		s_suppress = false;
		s_chordHold = 0;
		s_chordFired = false;
	}

	void EndDrive()
	{
		if (s_dirty) Save();
		RideViews::Flush();
		s_edit = false;
		s_suppress = false;
		s_section.clear();
		s_cur = nullptr;
	}

	void Reload()
	{
		bool active = s_cur != nullptr;
		if (s_dirty) Save();
		s_trims.clear();
		s_loaded = false;
		EnsureLoaded();
		if (active) s_cur = &s_trims[s_section];
	}

	float Height() { return s_cur ? s_cur->height : 0; }
	float Dist() { return s_cur ? s_cur->dist : 0; }

	const char* UpdateInput(float dt, bool allowInput)
	{
		if (!s_cur || !allowInput) return nullptr;
		if (((bool(__cdecl*)())0x4A4040)()) return nullptr;	//console open
		UInt16 buttons = s_hookLive ? s_snapPad
			: ((const volatile XINPUT_GAMEPAD_EX*)0x11F35A8)->wButtons;
		//toggle: numpad * edge, or both stick clicks held half a second
		bool kbToggle = EditKey(0);
		bool toggled = kbToggle && !s_prevKbToggle;
		s_prevKbToggle = kbToggle;
		if ((buttons & 0xC0) == 0xC0) {
			s_chordHold += dt;
			if (s_chordHold >= 0.5f && !s_chordFired) { s_chordFired = true; toggled = true; }
		}
		else { s_chordHold = 0; s_chordFired = false; }
		if (toggled) {
			s_edit = !s_edit;
			s_suppress = s_edit;
			if (s_edit) {
				char up[32], down[32], in[32], out[32], reset[32];
				KeyName(1, up); KeyName(2, down); KeyName(3, in); KeyName(4, out); KeyName(5, reset);
				snprintf(s_msg, sizeof(s_msg), "Camera edit on: %s/%s height, %s/%s distance, %s reset. Pad: d-pad, Y resets.",
					up, down, in, out, reset);
				return s_msg;
			}
			bool saved = s_dirty;
			if (s_dirty) Save();
			return saved ? "Camera edit off, saved." : "Camera edit off.";
		}
		if (!s_edit) return nullptr;
		float up = (EditKey(1) || (buttons & 1)) ? 1.0f : 0;
		float down = (EditKey(2) || (buttons & 2)) ? 1.0f : 0;
		float out = (EditKey(4) || (buttons & 8)) ? 1.0f : 0;
		float in = (EditKey(3) || (buttons & 4)) ? 1.0f : 0;
		bool reset = EditKey(5) || (buttons & 0x8000);
		bool resetEdge = reset && !s_prevReset;
		s_prevReset = reset;
		if (resetEdge) {
			s_cur->height = 0;
			s_cur->dist = 0;
			s_dirty = true;
			return "Camera reset.";
		}
		if (up == down && in == out) return nullptr;
		s_cur->height += (up - down) * 45.0f * dt;
		s_cur->dist += (out - in) * 80.0f * dt;
		if (s_cur->height > 200.0f) s_cur->height = 200.0f;
		else if (s_cur->height < -100.0f) s_cur->height = -100.0f;
		if (s_cur->dist > 400.0f) s_cur->dist = 400.0f;
		else if (s_cur->dist < -200.0f) s_cur->dist = -200.0f;
		s_dirty = true;
		return nullptr;
	}
}
