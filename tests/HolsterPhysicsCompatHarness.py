"""Exercise HolsterPhysicsCompat JIP GetNifBlockTranslationAlt guard against B42 BnB contracts.

The stand-in for JIP decodes the compiled argument bytes the way xNVSE's ExtractArgsEx does
(GameAPI.cpp v_ExtractArgsEx) and counts every inline expression it evaluates, so each case can
assert that the guard never evaluates an argument itself.
"""

from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/holster_physics_compat_20261206'
WORK.mkdir(parents=True, exist_ok=True)
runtime = (ROOT / 'drivables/HolsterPhysicsCompat.cpp').read_text()
match = re.search(r'namespace Drivables::HolsterPhysicsCompat \{.*\n\}', runtime, re.S)
assert match, 'HolsterPhysicsCompat namespace not found'
production = match.group()
assert 'ExtractArgsEx' not in production, 'guard must not extract (evaluate) arguments itself'

code = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <strings.h>
#define _strnicmp strncasecmp
using UInt32 = std::uint32_t;
using UInt16 = std::uint16_t;
using UInt8 = std::uint8_t;
using SInt32 = std::int32_t;
struct NiVector3 { float x, y, z; };
struct TESObjectREFR { NiVector3 position{}; };
struct PlayerCharacter : TESObjectREFR {
	static PlayerCharacter* GetSingleton();
};
static PlayerCharacter g_player, g_otherPlayer;
static PlayerCharacter* g_livePlayer = &g_player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return g_livePlayer; }
struct Script {};
struct VarData { double num = 0; };
struct ScriptVar { UInt32 id = 0; UInt32 unk04 = 0; VarData data{}; UInt8 type = 0; };
static ScriptVar g_vx{1}, g_vy{2}, g_vz{3}, g_vWorld{4}, g_vRemote{9};
struct VarNode { ScriptVar* data; VarNode* next; };
static VarNode g_nWorld{&g_vWorld, nullptr}, g_nz{&g_vz, &g_nWorld}, g_nGap{nullptr, &g_nz}, g_ny{&g_vy, &g_nGap}, g_nx{&g_vx, &g_ny};
struct VarList { VarNode* Head() { return &g_nx; } };
static VarList g_varList;
struct ScriptLocals {
	VarList* m_vars = &g_varList;
	ScriptVar* GetVariable(UInt32 id) const
	{
		for (ScriptVar* v : {&g_vx, &g_vy, &g_vz, &g_vWorld})
			if (v->id == id) return v;
		return nullptr;
	}
};
static ScriptLocals g_locals;
struct ParamInfo { const char* typeStr; UInt32 typeID; UInt32 isOptional; };
enum { kParamType_String = 0x00, kParamType_Integer = 0x01, kParamType_ScriptVariable = 0x2D };
#define COMMAND_ARGS ParamInfo* paramInfo, UInt8* scriptData, TESObjectREFR* thisObj, TESObjectREFR* containingObj, Script* scriptObj, ScriptLocals* eventList, double* result, UInt32* opcodeOffsetPtr
#define PASS_COMMAND_ARGS paramInfo, scriptData, thisObj, containingObj, scriptObj, eventList, result, opcodeOffsetPtr
typedef bool (*Cmd_Execute)(COMMAND_ARGS);
struct CommandInfo {
	const char* longName;
	UInt32 numParams;
	ParamInfo* params;
	Cmd_Execute execute;
};
struct PluginInfo { const char* name; };
struct NVSECommandTableInterface {
	CommandInfo* (*GetByName)(const char*);
	const PluginInfo* (*GetParentPlugin)(const CommandInfo*);
};
struct NVSEScriptInterface {};
namespace Drivables {
	static UInt32 g_playerVehicle = 0;
	static bool g_passengerRides = false;
	UInt32 GetPlayerVehicle() { return g_playerVehicle; }
	namespace PlayerSeat { bool Rides() { return g_passengerRides; } }
	static int g_logs = 0;
	template<class... T> void Log(const char*, T...) { ++g_logs; }
}

//compiled argument builders, byte layouts from xnvse GameAPI.cpp DefaultCommandParseHook and ScriptTokens.cpp Write
struct Args {
	std::vector<UInt8> b;
	void u16(UInt16 v) { b.push_back(v & 0xFF); b.push_back(v >> 8); }
	void u32(UInt32 v) { u16(v & 0xFFFF); u16(v >> 16); }
	Args& count(UInt16 n) { u16(n); return *this; }
	Args& str(const char* s) { u16(std::strlen(s)); b.insert(b.end(), s, s + std::strlen(s)); return *this; }
	Args& rawByte(UInt8 v) { b.push_back(v); return *this; }
	Args& ovStr(const char* s) { u16(2 + 1 + 2 + std::strlen(s)); b.push_back('S'); u16(std::strlen(s)); b.insert(b.end(), s, s + std::strlen(s)); return *this; }
	Args& ovVar(UInt16 idx, UInt16 refIdx = 0) { u16(8); b.push_back('V'); b.push_back(0); u16(refIdx); u16(idx); return *this; }
	Args& ovByte(UInt8 v) { u16(4); b.push_back('B'); b.push_back(v); return *this; }
	Args& exprStr(const char* s) { u16(0xFFFF); return ovStr(s); }
	Args& exprVar(UInt16 idx, UInt16 refIdx = 0) { u16(0xFFFF); return ovVar(idx, refIdx); }
	Args& var(char code, UInt16 idx) { b.push_back(code); u16(idx); return *this; }
	Args& remoteVar(UInt16 refIdx, UInt16 idx) { b.push_back('r'); u16(refIdx); return var('f', idx); }
	Args& n(SInt32 v) { b.push_back('n'); u32((UInt32)v); return *this; }
	Args& z(double v) { b.push_back('z'); UInt8 raw[8]; std::memcpy(raw, &v, 8); b.insert(b.end(), raw, raw + 8); return *this; }
};

static int g_prevCalls = 0, g_evaluations = 0;
static UInt32 g_prevSeenOffset = 0;
static std::string g_lastName;
static bool g_socketExists = true, g_dismountInPrev = false, g_swapPlayerInPrev = false;

static UInt16 R16(const UInt8* p) { UInt16 v; std::memcpy(&v, p, 2); return v; }

static ScriptVar* ResolveVar(const UInt8*& p, ScriptLocals* locals)
{
	if (*p == 'r') {
		p += 6;
		return &g_vRemote;
	}
	ScriptVar* v = locals->GetVariable(R16(p + 1));
	p += 3;
	return v;
}

//stands in for jip: decodes the args once, evaluating each 0xFFFF expression exactly once
static bool OriginalGetNifTransAlt(COMMAND_ARGS)
{
	++g_prevCalls;
	g_prevSeenOffset = *opcodeOffsetPtr;
	const UInt8* start = scriptData + *opcodeOffsetPtr;
	const UInt8* p = start;
	UInt32 numArgs = R16(p);
	p += 2;
	bool override = numArgs > 0x7FFF;
	if (override) numArgs = *p++;
	assert(numArgs <= 6);
	std::string name;
	ScriptVar* outs[3] = {};
	UInt32 world = 0;
	for (UInt32 i = 0; i < numArgs; i++) {
		if (override || R16(p) == 0xFFFF) {
			if (!override) p += 2;
			++g_evaluations;
			UInt16 len = R16(p);
			const UInt8* tok = p + 2;
			if (*tok == 'S') name.assign((const char*)tok + 3, R16(tok + 1));
			else if (*tok == 'B' && i == 4) world = tok[1];
			else if (*tok == 'V' && i >= 1 && i <= 3) outs[i - 1] = R16(tok + 2) ? &g_vRemote : eventList->GetVariable(R16(tok + 4));
			else if (*tok == 'V' && i == 4) world = (UInt32)eventList->GetVariable(R16(tok + 4))->data.num;
			p += len;
			continue;
		}
		if (i == 0) {
			UInt16 len = R16(p);
			name.assign((const char*)p + 2, len);
			p += 2 + len;
		} else if (i <= 3) {
			outs[i - 1] = ResolveVar(p, eventList);
		} else if (*p == 'n') {
			SInt32 v;
			std::memcpy(&v, p + 1, 4);
			if (i == 4) world = v;
			p += 5;
		} else if (*p == 'z') {
			double v;
			std::memcpy(&v, p + 1, 8);
			if (i == 4) world = (UInt32)v;
			p += 9;
		} else {
			ScriptVar* v = ResolveVar(p, eventList);
			if (i == 4) world = (UInt32)v->data.num;
		}
	}
	*opcodeOffsetPtr += p - start;
	g_lastName = name;
	if (g_dismountInPrev) Drivables::g_playerVehicle = 0, Drivables::g_passengerRides = false;
	if (g_swapPlayerInPrev) g_livePlayer = &g_otherPlayer;
	bool isSocket = strncasecmp(name.c_str(), "B42BnBSocket", 12) == 0;
	if (isSocket && !g_socketExists) return true;
	for (ScriptVar* v : outs) if (v) v->data.num = world ? 999.0 : 555.0;
	*result = 1.0;
	return true;
}

static ParamInfo g_params[6] = {
	{"", kParamType_String, 0},
	{"", kParamType_ScriptVariable, 0},
	{"", kParamType_ScriptVariable, 0},
	{"", kParamType_ScriptVariable, 0},
	{"", kParamType_Integer, 1},
	{"", kParamType_Integer, 1},
};
static CommandInfo g_cmd = {"GetNifBlockTranslationAlt", 6, g_params, OriginalGetNifTransAlt};
static PluginInfo g_plugin = {"JIP LN NVSE"};
static CommandInfo* MockGetByName(const char* n) { return std::strcmp(n, "GetNifBlockTranslationAlt") == 0 ? &g_cmd : nullptr; }
static const PluginInfo* MockGetParent(const CommandInfo* c) { return c == &g_cmd ? &g_plugin : nullptr; }

''' + production + r'''

static const UInt32 kOffset = 40;
static double g_res = 0;
static UInt32 g_off = 0;
static int g_prevBefore = 0, g_evalBefore = 0;

static void Invoke(const Args& args, TESObjectREFR* ref, double preset = 0)
{
	std::vector<UInt8> data(kOffset, 0xCC);
	data.insert(data.end(), args.b.begin(), args.b.end());
	for (ScriptVar* v : {&g_vx, &g_vy, &g_vz}) v->data.num = -1.0;
	g_res = preset;
	g_off = kOffset;
	g_prevBefore = g_prevCalls;
	g_evalBefore = g_evaluations;
	assert(g_cmd.execute(g_params, data.data(), ref, nullptr, nullptr, &g_locals, &g_res, &g_off));
	//previous handler ran once from the untouched offset and owns the advance
	assert(g_prevCalls == g_prevBefore + 1 && g_prevSeenOffset == kOffset && g_off == kOffset + args.b.size());
}

static int Evaluated() { return g_evaluations - g_evalBefore; }
static bool Outputs(double x, double y, double z) { return g_vx.data.num == x && g_vy.data.num == y && g_vz.data.num == z; }

static Args B42Socket(const char* name = "B42BnBSocket1")
{
	return Args().count(6).str(name).exprVar(1).exprVar(2).exprVar(3).n(1).n(1);
}

int main()
{
	NVSECommandTableInterface tbl{MockGetByName, MockGetParent};
	NVSEScriptInterface scr{};

	//rejects wrong plugin or mismatched param signature
	g_plugin.name = "Other Plugin";
	Drivables::HolsterPhysicsCompat::InitHooks(&tbl);
	assert(g_cmd.execute == OriginalGetNifTransAlt);
	g_plugin.name = "JIP LN NVSE";
	g_params[2].typeID = kParamType_Integer;
	Drivables::HolsterPhysicsCompat::InitHooks(&tbl);
	assert(g_cmd.execute == OriginalGetNifTransAlt);
	g_params[2].typeID = kParamType_ScriptVariable;

	//installs once and chains cleanly
	Drivables::HolsterPhysicsCompat::InitHooks(&tbl);
	assert(g_cmd.execute == Drivables::HolsterPhysicsCompat::GetNifTransAlt);
	Drivables::HolsterPhysicsCompat::InitHooks(&tbl);
	assert(Drivables::HolsterPhysicsCompat::s_previous == OriginalGetNifTransAlt);

	g_player.position = {123.5f, -456.25f, 78.0f};
	g_otherPlayer.position = {1.0f, 2.0f, 3.0f};
	TESObjectREFR npc{};

	//on foot: forwarded untouched, three inline output expressions evaluated once each
	Invoke(B42Socket(), &g_player);
	assert(Evaluated() == 3 && g_res == 1.0 && Outputs(999.0, 999.0, 999.0));

	//driving: B42 socket world query (B42 Socket1.gek shape) answers the player position, evaluated once
	Drivables::g_playerVehicle = 0xFF00225C;
	int logsBefore = Drivables::g_logs;
	Invoke(B42Socket(), &g_player);
	assert(Evaluated() == 3 && g_res == 1.0 && Outputs(123.5, -456.25, 78.0));
	assert(Drivables::g_logs == logsBefore + 1);
	Invoke(B42Socket(), &g_player);
	assert(Drivables::g_logs == logsBefore + 1);

	//classic variable outputs, case-insensitive match, passenger seat, z literal world flag
	Drivables::g_playerVehicle = 0;
	Drivables::g_passengerRides = true;
	Invoke(Args().count(5).str("b42bnbsocket15").var('f', 1).var('s', 2).var('f', 3).z(1.0), &g_player);
	assert(Evaluated() == 0 && g_res == 1.0 && Outputs(123.5, -456.25, 78.0));

	//socket jip reports missing stays a failure, even over a stale non-zero result
	g_socketExists = false;
	Invoke(B42Socket(), &g_player, 5.0);
	assert(Evaluated() == 3 && g_res == 0.0 && Outputs(-1.0, -1.0, -1.0));
	g_socketExists = true;

	//unrelated nodes reach jip unchanged and are evaluated exactly once
	for (const char* other : {"Bip01 Spine2", "B42BnBHeadCld", "B42BnBStock1", "B42BnBPhys1", "B42BnBSocke"}) {
		Invoke(Args().count(6).str(other).exprVar(1).exprVar(2).exprVar(3).n(1).n(1), &g_player);
		assert(Evaluated() == 3 && g_lastName == other && g_res == 1.0 && Outputs(999.0, 999.0, 999.0));
	}

	//non-literal node name is forwarded untouched, even when it names a socket
	Invoke(Args().count(6).exprStr("B42BnBSocket1").exprVar(1).exprVar(2).exprVar(3).n(1).n(1), &g_player);
	assert(Evaluated() == 4 && g_lastName == "B42BnBSocket1" && Outputs(999.0, 999.0, 999.0));

	//local-space, omitted world flag and variable world flag are forwarded untouched
	Invoke(Args().count(6).str("B42BnBSocket1").exprVar(1).exprVar(2).exprVar(3).n(0).n(1), &g_player);
	assert(Outputs(555.0, 555.0, 555.0));
	Invoke(Args().count(4).str("B42BnBSocket1").exprVar(1).exprVar(2).exprVar(3), &g_player);
	assert(Evaluated() == 3 && Outputs(555.0, 555.0, 555.0));
	g_vWorld.data.num = 1.0;
	Invoke(Args().count(5).str("B42BnBSocket1").var('f', 1).var('f', 2).var('f', 3).var('f', 4), &g_player);
	assert(Outputs(999.0, 999.0, 999.0));

	//remote outputs and remote expression variables are forwarded untouched
	Invoke(Args().count(5).str("B42BnBSocket1").var('f', 1).remoteVar(7, 2).var('f', 3).n(1), &g_player);
	assert(g_vx.data.num == 999.0 && g_vRemote.data.num == 999.0);
	Invoke(Args().count(5).str("B42BnBSocket1").exprVar(1).exprVar(2, 7).exprVar(3).n(1), &g_player);
	assert(Evaluated() == 3 && g_vx.data.num == 999.0 && g_vRemote.data.num == 999.0 && g_vz.data.num == 999.0);

	//compiler-override argument block is forwarded untouched
	Invoke(Args().count(0xFFFF).rawByte(6).ovStr("B42BnBSocket1").ovVar(1).ovVar(2).ovVar(3).ovByte(1).ovByte(1), &g_player);
	assert(Evaluated() == 6 && g_lastName == "B42BnBSocket1" && Outputs(999.0, 999.0, 999.0));

	//non-player ref passes through while the player is mounted
	Invoke(B42Socket(), &npc);
	assert(Evaluated() == 3 && Outputs(999.0, 999.0, 999.0));

	//dismount or player swap inside the previous handler leaves jip's answer
	g_dismountInPrev = true;
	Invoke(B42Socket(), &g_player);
	assert(Outputs(999.0, 999.0, 999.0));
	g_dismountInPrev = false;
	Drivables::g_passengerRides = true;
	g_swapPlayerInPrev = true;
	Invoke(B42Socket(), &g_player);
	assert(Outputs(999.0, 999.0, 999.0));
	g_swapPlayerInPrev = false;
	g_livePlayer = &g_player;

	//dismounted: forwarded untouched
	Drivables::g_passengerRides = false;
	Invoke(B42Socket(), &g_player);
	assert(Evaluated() == 3 && Outputs(999.0, 999.0, 999.0));

	std::puts("holster physics compat JIP GetNifBlockTranslationAlt guard contracts passed");
}
'''

cpp = WORK / 'holster_physics_compat.cpp'
exe = WORK / 'holster_physics_compat'
cpp.write_text(code)
subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                '-fno-omit-frame-pointer', str(cpp), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
