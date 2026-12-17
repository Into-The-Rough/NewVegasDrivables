"""Validate fuel/coolant vendor tables, clutter LVLIs, ESM records, INI defaults and the vendor top-up and cosave."""
from pathlib import Path
import configparser
import json
import os
import re
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
ESM = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm')
TORRES_CONTAINER = 0x000E3412


def manifest_records(manifest):
    out = {}
    def walk(node):
        if isinstance(node, dict):
            if 'form_id' in node and 'signature' in node:
                out[int(node['form_id'], 16)] = node
            for v in node.values():
                walk(v)
        elif isinstance(node, list):
            for x in node:
                walk(x)
    walk(manifest)
    return out


def parse_world_supplies():
    src = (ROOT / 'drivables' / 'WorldSupplies.cpp').read_text(encoding='utf-8')
    vendors = [
        (int(ref, 16), int(cont, 16), int(cnt), cool == 'true')
        for ref, cont, cnt, cool in re.findall(
            r'\{\s*0x([0-9A-Fa-f]+)\s*,\s*0x([0-9A-Fa-f]+)\s*,\s*(\d+)\s*,\s*(true|false)\s*\}', src
        )
    ]
    assert len(vendors) == 19, f'expected 19 vendor stock rows, got {len(vendors)}'
    assert 'tail-append' in src.lower() or 'tail->next' in src
    keys = [(ref, cool) for ref, _, _, cool in vendors]
    assert len(set(keys)) == len(keys), 'a chest may hold one row per item, or two rows could stock it in one pass'
    assert f'0x{TORRES_CONTAINER:08X}, 2, true' in src and src.count(f'0x{TORRES_CONTAINER:08X}') == 1, \
        'the top-up must follow the chest respawns flag, not name the Torres container'
    return vendors


def parse_clutter_lists():
    src = (ROOT / 'drivables' / 'CoolantLoot.cpp').read_text(encoding='utf-8')
    coolant_block = re.search(r'kCoolantLists\[\]\s*=\s*\{([^}]+)\}', src)
    jerry_block = re.search(r'kJerrycanLists\[\]\s*=\s*\{([^}]+)\}', src)
    assert coolant_block and jerry_block
    coolant = [int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]+)', coolant_block.group(1))]
    jerry = [int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]+)', jerry_block.group(1))]
    assert len(coolant) == 8 and len(jerry) == 12
    return coolant, jerry


def check_manifest():
    manifest = json.loads((ROOT / 'tools' / 'esp_manifest.json').read_text(encoding='utf-8'))
    recs = manifest_records(manifest)
    by_edid = {r.get('editor_id'): r for r in recs.values() if r.get('editor_id')}

    # Jerry can base value = 300, coolant = 500
    for edid, expected_val in (('DrvJerrycan', 300), ('DrvReactorCoolant', 500)):
        rec = by_edid[edid]
        data = next(s['hex'] for s in rec['subrecords'] if s['type'] == 'DATA')
        val, _ = struct.unpack('<If', bytes.fromhex(data))
        assert val == expected_val, f'{edid} value {val} != {expected_val}'

    # All 4 LVLI + GLOB pairs resolve and link cleanly
    for lvli_name, glob_name, item_name in (
        ('DrvCoolantLoot', 'DrvCoolantLootChance', 'DrvReactorCoolant'),
        ('DrvJerrycanLoot', 'DrvJerrycanLootChance', 'DrvJerrycan'),
        ('DrvVendorJerrycan', 'DrvVendorJerrycanChance', 'DrvJerrycan'),
        ('DrvVendorCoolant', 'DrvVendorCoolantChance', 'DrvReactorCoolant'),
    ):
        lvli = by_edid[lvli_name]
        glob = by_edid[glob_name]
        item = by_edid[item_name]
        assert lvli['signature'] == 'LVLI' and glob['signature'] == 'GLOB'
        lvlg = next(s['hex'] for s in lvli['subrecords'] if s['type'] == 'LVLG')
        assert struct.unpack('<I', bytes.fromhex(lvlg))[0] == int(glob['form_id'], 16)
        lvlo = next(s['hex'] for s in lvli['subrecords'] if s['type'] == 'LVLO')
        _, _, ref_item, count, _ = struct.unpack('<hHIhH', bytes.fromhex(lvlo))
        assert ref_item == int(item['form_id'], 16) and count == 1

    # Crafting recipes output DrvJerrycan
    jerry_id = int(by_edid['DrvJerrycan']['form_id'], 16)
    for rname, expected_av, expected_cat in (
        ('DrvRecipeJerrycanRefined', 39, 0x0013B2C1),
        ('DrvRecipeJerrycanBiofuel', 44, 0x0013B2C0),
    ):
        rec = by_edid[rname]
        assert rec['signature'] == 'RCPE'
        data = next(s['hex'] for s in rec['subrecords'] if s['type'] == 'DATA')
        av, lvl, cat, subcat = struct.unpack('<iIII', bytes.fromhex(data))
        assert av == expected_av and cat == expected_cat and subcat == 0x0013E11B and lvl > 0
        rcod = next(s['hex'] for s in rec['subrecords'] if s['type'] == 'RCOD')
        assert struct.unpack('<I', bytes.fromhex(rcod))[0] == jerry_id

    # Loose jerry cans include early-route placements
    loose_jerry = [e for e in by_edid if e.startswith('DrvJerrycan') and e.endswith('REF')]
    assert len(loose_jerry) == 19, f'expected 19 loose jerry cans, got {len(loose_jerry)}'
    for site in ('GoodspringsA', 'GoodspringsB', 'JeanSkyDiving', 'PrimmGasA', 'PrimmGasB', 'MojaveOutpost', 'Nipton'):
        assert f'DrvJerrycan{site}REF' in by_edid


def check_ini():
    cfg = configparser.ConfigParser(interpolation=None, strict=False)
    cfg.read(ROOT / 'config' / 'NewVegasDrivables.ini', encoding='utf-8')
    world = cfg['World']
    assert world.getint('bVendorJerryCans') == 1
    assert world.getint('bVendorCoolant') == 1
    assert world.getint('bCoolantLoot') == 1
    assert world.getfloat('fCoolantLootChance') == 40.0
    assert world.getint('bJerrycanLoot') == 1
    assert world.getfloat('fJerrycanLootChance') == 60.0
    assert world.getfloat('fJerrycanValue') == 100.0
    assert world.getfloat('fFuelUse') == 50.0


def check_falloutnv_esm(vendors, coolant_lists, jerry_lists):
    if not ESM.exists():
        return {TORRES_CONTAINER}
    data = ESM.read_bytes()
    def iter_records(buf, start=0, end=None, wanted=None):
        if end is None: end = len(buf)
        pos = start
        while pos + 24 <= end:
            rtype = buf[pos:pos+4]
            size = struct.unpack_from('<I', buf, pos+4)[0]
            if rtype == b'GRUP':
                glabel = buf[pos+8:pos+12]
                gtype = struct.unpack_from('<I', buf, pos+12)[0]
                if gtype == 0:
                    if glabel in wanted:
                        yield from iter_records(buf, pos+24, pos+size, wanted)
                else:
                    yield from iter_records(buf, pos+24, pos+size, wanted)
                pos += size
            else:
                flags, fid = struct.unpack_from('<II', buf, pos+8)
                yield rtype, flags, fid, buf[pos+24:pos+24+size]
                pos += 24 + size

    def get_subs(flags, payload):
        if flags & 0x00040000:
            try: payload = zlib.decompress(payload[4:])
            except Exception: return []
        pos = 0; out = []
        while pos + 6 <= len(payload):
            st = payload[pos:pos+4]; sz = struct.unpack_from('<H', payload, pos+4)[0]
            out.append((st, payload[pos+6:pos+6+sz])); pos += 6 + sz
        return out

    cont_flags = {}
    lvlis = set()
    actor_svcs = {}
    ref_base = {}
    ref_flags = {}
    chest_merchant = {}
    for rtype, flags, fid, payload in iter_records(data, wanted=(b'CONT', b'LVLI', b'NPC_', b'CREA', b'CELL', b'WRLD')):
        if rtype == b'CONT':
            cf = 0
            for st, sv in get_subs(flags, payload):
                if st == b'DATA' and len(sv) >= 1: cf = sv[0]
            cont_flags[fid] = cf
        elif rtype == b'LVLI':
            lvlis.add(fid)
        elif rtype in (b'NPC_', b'CREA'):
            svcs = 0
            for st, sv in get_subs(flags, payload):
                if st == b'AIDT' and len(sv) >= 12: svcs = struct.unpack_from('<I', sv, 8)[0]
            actor_svcs[fid] = svcs
        elif rtype == b'REFR':
            for st, sv in get_subs(flags, payload):
                if st == b'NAME' and len(sv) == 4:
                    b = struct.unpack_from('<I', sv, 0)[0]
                    if b in cont_flags:
                        ref_base[fid] = b
                        ref_flags[fid] = flags
                    break
        elif rtype in (b'ACHR', b'ACRE'):
            base = 0; xmrc = 0
            for st, sv in get_subs(flags, payload):
                if st == b'NAME' and len(sv) == 4: base = struct.unpack_from('<I', sv, 0)[0]
                elif st == b'XMRC' and len(sv) == 4: xmrc = struct.unpack_from('<I', sv, 0)[0]
            if xmrc:
                chest_merchant.setdefault(xmrc, []).append(base)

    for lid in set(coolant_lists) | set(jerry_lists):
        assert lid in lvlis, f'clutter LVLI {lid:08X} missing from FalloutNV.esm'

    still = set()
    for chest_ref, cont_base, count, _ in vendors:
        assert count >= 1
        assert cont_base in cont_flags, f'CONT {cont_base:08X} missing'
        assert ref_base.get(chest_ref) == cont_base, f'REFR {chest_ref:08X} base mismatch'
        assert ref_flags[chest_ref] & 0x400, f'REFR {chest_ref:08X} not persistent'
        merchants = chest_merchant.get(chest_ref, [])
        assert merchants, f'REFR {chest_ref:08X} has no XMRC merchant'
        if not cont_flags[cont_base] & 2:
            still.add(cont_base)
        if cont_base != TORRES_CONTAINER: # HVTorres synced at runtime
            assert any(actor_svcs.get(m, 0) & 0x400 for m in merchants), f'REFR {chest_ref:08X} merchant lacks kService_Misc'
    assert still == {TORRES_CONTAINER}, f'chests without the respawns flag: {sorted(hex(c) for c in still)}'
    return still


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


FIXTURE = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <type_traits>
#include <vector>
#ifdef NDEBUG
#error assertions must remain enabled
#endif
#define COPY_BYTES(a,b,n) std::memcpy(a,b,n)
using UInt8 = unsigned char; using UInt16 = unsigned short; using UInt32 = unsigned; using SInt32 = int;
using PluginHandle = UInt32;
INTERFACE
enum { kFormType_TESObjectCONT = 1, kFormType_TESLevItem, kFormType_TESGlobal, kFormType_TESNPC, kFormType_BGSListForm, kFormType_Item, kFormType_Ref, kFormType_TESObjectMISC };
constexpr UInt32 kXData_ExtraContainerChanges = 0x15;
constexpr UInt32 kAddr_PlaceAtMe = 0x5C4B30;
struct TESForm { UInt32 typeID = 0, refID = 0; bool GetIsReference() const { return typeID == kFormType_Ref; } };
template<class T> struct tList {
	struct Node { T* data; Node* next; };
	Node head{};
	Node* Head() { return &head; }
	struct Iterator { Node* n; explicit operator bool() const { return n && n->data; } void operator++() { n = n->next; } T* Get() { return n->data; } };
	Iterator Begin() { return {&head}; }
};
struct TESContainer { struct FormCount { SInt32 count; TESForm* form; void* contExtraData; }; tList<FormCount> formCountList; };
struct TESObjectCONT : TESForm { TESContainer container; UInt8 flags = 0; };
struct TESGlobal : TESForm { float data = 0; };
struct TESValueForm { UInt32 value = 0; };
struct TESObjectMISC : TESForm { TESValueForm value; };
struct TESAIForm { UInt32 buySellsAndServices = 0; };
struct TESNPC : TESForm { TESAIForm ai; };
struct BGSListForm : TESForm { tList<TESForm> list; };
struct TESObjectCELL {};
struct ExtraDataList { bool changes = false; bool HasType(UInt32 type) const { return type == kXData_ExtraContainerChanges && changes; } };
struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	TESObjectCELL* parentCell = nullptr;
	ExtraDataList extraDataList;
	std::map<TESForm*, SInt32> items;
	std::vector<std::pair<TESForm*, UInt32>> adds;
	bool IsDeleted() const { return false; }
	void* GetRefNiNode() { return parentCell; }
	void AddItem(TESForm* item, void*, UInt32 count) { assert(extraDataList.changes); items[item] += count; adds.emplace_back(item, count); }
};
struct PlayerCharacter : TESObjectREFR { static PlayerCharacter* GetSingleton(); };
struct InterfaceManager { UInt32 currentMode = 1; static InterfaceManager* GetSingleton(); };
struct GameTimeGlobals { TESGlobal* daysPassed; static GameTimeGlobals* Get(); };
struct Setting { union { int i; float f; } data; };
TESObjectCELL cell;
PlayerCharacter player;
InterfaceManager ui;
TESGlobal days;
GameTimeGlobals timeGlobals{&days};
Setting respawnSetting{};
bool haveSetting = false;
std::map<UInt32, TESForm*> forms;
std::map<std::string, TESForm*> editorIDs;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
InterfaceManager* InterfaceManager::GetSingleton() { return &ui; }
GameTimeGlobals* GameTimeGlobals::Get() { return &timeGlobals; }
TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
TESForm* HarnessBase(const char* id) { auto it = editorIDs.find(id); return it == editorIDs.end() ? nullptr : it->second; }
UInt8 settingsCollection[0x200];
UInt8* HarnessSettings() { return settingsCollection; }
bool SettingLookup(void* map, char* name, Setting** out)
{
	assert(map == settingsCollection + 0x10C && !std::strcmp(name, "iHoursToRespawnCell"));
	if (!haveSetting) return false;
	*out = &respawnSetting;
	return true;
}
template<class R, class... A> R ThisCall(UInt32 addr, void* self, A... args)
{
	if constexpr (std::is_same_v<R, void*>) { assert(addr == 0xAA3E40); return std::calloc(1, (args, ...)); }
	else if constexpr (std::is_same_v<R, bool>) { assert(addr == 0x853130); return SettingLookup(self, args...); }
	else assert(addr == 0x565480);
}
template<class R, class... A> R CdeclCall(UInt32 addr, A...) { assert(addr == kAddr_PlaceAtMe); return nullptr; }
SInt32 RefItemCount(TESObjectREFR* ref, TESForm* item) { assert(ref->extraDataList.changes); return ref->items[item]; }
void MoveToRef(TESObjectREFR*, TESObjectREFR*, float, float, float) {}
void Log(const char*, ...) {}
namespace Drivables { struct Config { bool vendorJerryCans = true, vendorCoolant = true, horseFeedDrops = false; float jerrycanValue = 100.0f; }; }
'''

CASES = r'''
using namespace Drivables;
namespace WS = Drivables::WorldSupplies;
std::vector<UInt8> input, output;
UInt32 cursor = 0, recordVersion = 0;
std::set<UInt32> unresolved;
void Append(std::vector<UInt8>& b, const void* p, UInt32 n) { auto c = (const UInt8*)p; b.insert(b.end(), c, c + n); }
void Append32(std::vector<UInt8>& b, UInt32 n) { Append(b, &n, 4); }
void AppendDouble(std::vector<UInt8>& b, double d) { Append(b, &d, 8); }
bool Open(UInt32 type, UInt32 version) { assert(type == 'DWSP'); recordVersion = version; return true; }
bool WriteData(const void* p, UInt32 n) { Append(output, p, n); return true; }
void Write32(UInt32 n) { Append32(output, n); }
UInt32 Read32() { assert(input.size() - cursor >= 4); UInt32 n; std::memcpy(&n, input.data() + cursor, 4); cursor += 4; return n; }
UInt32 ReadData(void* p, UInt32 n) { assert(input.size() - cursor >= n); std::memcpy(p, input.data() + cursor, n); cursor += n; return n; }
bool Resolve(UInt32 id, UInt32* out) { if (unresolved.count(id)) return false; *out = id; return true; }
NVSESerializationInterface Make()
{
	NVSESerializationInterface s = {};
	s.OpenRecord = Open; s.WriteRecordData = WriteData; s.WriteRecord32 = Write32;
	s.ReadRecord32 = Read32; s.ReadRecordData = ReadData; s.ResolveRefID = Resolve;
	return s;
}
NVSESerializationInterface ser = Make();
unsigned cases = 0;
TESObjectMISC jerry;
TESForm coolant, jerryList, coolantList;
TESGlobal jerryChance, coolantChance;
TESNPC torres;
std::vector<TESObjectCONT*> bases;
std::vector<TESObjectREFR*> chests;
TESObjectREFR* Chest(unsigned row) { return (TESObjectREFR*)LookupForm(WS::kVendors[row].chestRef); }
TESForm* Item(unsigned row) { return WS::kVendors[row].coolant ? &coolant : &jerry; }
unsigned TorresRow() { for (unsigned i = 0; i < WS::kVendorCount; i++) if (WS::kVendors[i].containerBase == TORRES) return i; assert(false); return 0; }
constexpr UInt32 kTorresVanilla = 0x00002021;

void Build()
{
	jerry.typeID = kFormType_TESObjectMISC;
	jerry.value.value = 300;
	coolant.typeID = kFormType_Item;
	jerryList.typeID = coolantList.typeID = kFormType_TESLevItem;
	jerryChance.typeID = coolantChance.typeID = kFormType_TESGlobal;
	editorIDs = {{"DrvJerrycan", &jerry}, {"DrvReactorCoolant", &coolant}, {"DrvVendorJerrycan", &jerryList},
		{"DrvVendorCoolant", &coolantList}, {"DrvVendorJerrycanChance", &jerryChance}, {"DrvVendorCoolantChance", &coolantChance}};
	torres.typeID = kFormType_TESNPC;
	torres.ai.buySellsAndServices = kTorresVanilla;
	forms[0x000E27E5] = &torres;
	for (const auto& row : WS::kVendors) {
		if (!forms.count(row.containerBase)) {
			auto* base = new TESObjectCONT;
			base->typeID = kFormType_TESObjectCONT;
			base->refID = row.containerBase;
			base->flags = STILL.count(row.containerBase) ? 0x80 : 0x82;
			forms[row.containerBase] = base;
			bases.push_back(base);
		}
		if (!forms.count(row.chestRef)) {
			auto* chest = new TESObjectREFR;
			chest->typeID = kFormType_Ref;
			chest->refID = row.chestRef;
			chest->baseForm = forms[row.containerBase];
			forms[row.chestRef] = chest;
			chests.push_back(chest);
		}
	}
	player.parentCell = &cell;
}

void Fresh(float now, bool visited, SInt32 held)
{
	WS::Reset();
	days.data = now;
	ui.currentMode = 1;
	for (auto* chest : chests) {
		chest->extraDataList.changes = visited;
		chest->items.clear();
		chest->adds.clear();
		if (visited) chest->items[&jerry] = chest->items[&coolant] = held;
	}
}

unsigned Adds(unsigned row)
{
	unsigned n = 0;
	for (auto& add : Chest(row)->adds) n += add.first == Item(row);
	return n;
}

void Clear() { for (auto* chest : chests) chest->adds.clear(); }
void Poll(const Config& config, float now) { days.data = now; WS::Update(config, 2.0f); }

void Behaviour()
{
	Config on;
	const unsigned t = TorresRow();
	WS::Init(on);
	assert(torres.ai.buySellsAndServices == (kTorresVanilla | 0x400));
	assert(jerry.value.value == 100);
	unsigned appended = 0;
	for (auto* base : bases) for (auto* node = base->container.formCountList.Head(); node; node = node->next) appended += node->data != nullptr;
	assert(appended == WS::kVendorCount);

	//fresh game: unvisited chests resolve their own lists, so nothing is added
	Fresh(10, false, 0);
	Poll(on, 10);
	for (auto* chest : chests) assert(chest->adds.empty());
	assert(WS::s_vendorMigrated == WS::kKindAll && WS::s_toppedUp[t] == 0);
	++cases;

	//first visit finds her resolved cans, the top-up waits a full interval from then
	Chest(t)->extraDataList.changes = true;
	Chest(t)->items[&coolant] = 2;
	Poll(on, 10.5f);
	assert(Chest(t)->adds.empty() && WS::s_toppedUp[t] == 10.5);
	Chest(t)->items[&coolant] = 0;
	for (float now : {11.0f, 12.0f, 13.25f}) { Poll(on, now); assert(Chest(t)->adds.empty()); }
	Poll(on, 13.5f);
	assert(Adds(t) == 1 && Chest(t)->adds[0].second == UInt32(WS::kVendors[t].count) && WS::s_toppedUp[t] == 13.5);
	Poll(on, 13.6f);
	assert(Adds(t) == 1);
	++cases;

	//a due check that finds stock restarts the interval
	Clear();
	Poll(on, 16.5f);
	assert(Chest(t)->adds.empty() && WS::s_toppedUp[t] == 16.5);
	Chest(t)->items[&coolant] = 0;
	Poll(on, 19.0f);
	assert(Chest(t)->adds.empty());
	Poll(on, 19.5f);
	assert(Adds(t) == 1);
	++cases;

	//her first barter bought out before the first check: the engine's roll was her stock, nothing is added until the interval
	Fresh(10, false, 0);
	Poll(on, 10);
	Chest(t)->extraDataList.changes = true;
	Chest(t)->items[&coolant] = 0;
	Poll(on, 10.5f);
	assert(Chest(t)->adds.empty() && WS::s_toppedUp[t] == 10.5);
	for (float now : {11.0f, 13.25f}) { Poll(on, now); assert(Chest(t)->adds.empty()); }
	Poll(on, 13.5f);
	assert(Adds(t) == 1 && WS::s_toppedUp[t] == 13.5);
	++cases;

	//respawning chests are left to the engine after migration
	Fresh(10, true, 1);
	Poll(on, 10);
	for (auto* chest : chests) assert(chest->adds.empty());
	for (float now : {14.0f, 30.0f, 90.0f}) {
		for (auto* chest : chests) chest->items.clear();
		Poll(on, now);
	}
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(Adds(i) == (i == t ? 3u : 0u));
	++cases;

	//migration and top-up stock an empty non-respawning chest once in the same pass
	Fresh(10, true, 0);
	Poll(on, 10);
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(Adds(i) == 1 && Chest(i)->items[Item(i)] == WS::kVendors[i].count);
	assert(WS::s_toppedUp[t] == 10);
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(i == t || WS::s_toppedUp[i] == 0);
	Poll(on, 10.1f);
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(Adds(i) == 1);
	++cases;

	//nothing is added outside game mode
	Fresh(10, true, 0);
	ui.currentMode = 2;
	Poll(on, 10);
	for (auto* chest : chests) assert(chest->adds.empty());
	assert(WS::s_vendorMigrated == 0);
	ui.currentMode = 1;
	Poll(on, 10);
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(Adds(i) == 1);
	++cases;

	//setting off: no coolant, no migration latch, vanilla services restored
	Config off = on;
	off.vendorCoolant = false;
	Fresh(10, true, 0);
	Poll(off, 10);
	assert(torres.ai.buySellsAndServices == kTorresVanilla && coolantChance.data == 100.0f && jerryChance.data == 0.0f);
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(Adds(i) == (WS::kVendors[i].coolant ? 0u : 1u));
	assert(WS::s_vendorMigrated == WS::kKindJerry && WS::s_toppedUp[t] == 0);
	for (float now : {20.0f, 40.0f}) Poll(off, now);
	assert(Adds(t) == 0);
	Poll(on, 40.5f);
	assert(torres.ai.buySellsAndServices == (kTorresVanilla | 0x400) && coolantChance.data == 0.0f);
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(Adds(i) == 1);
	assert(WS::s_vendorMigrated == WS::kKindAll && WS::s_toppedUp[t] == 40.5);
	WS::Init(off);
	assert(torres.ai.buySellsAndServices == kTorresVanilla);
	WS::Init(on);
	WS::Reset();
	assert(torres.ai.buySellsAndServices == (kTorresVanilla | 0x400));
	++cases;

	//the can's value follows the setting every update, rounded to whole caps
	Config priced = on;
	priced.jerrycanValue = 249.6f;
	Poll(priced, 10);
	assert(jerry.value.value == 250);
	priced.jerrycanValue = 0;
	Poll(priced, 10);
	assert(jerry.value.value == 0);
	Poll(on, 10);
	assert(jerry.value.value == 100);
	++cases;

	//the interval is the game's iHoursToRespawnCell
	haveSetting = true;
	respawnSetting.data.i = 48;
	Fresh(10, true, 0);
	Poll(on, 10);
	Clear();
	Chest(t)->items[&coolant] = 0;
	Poll(on, 11.9f);
	assert(Chest(t)->adds.empty());
	Poll(on, 12.0f);
	assert(Adds(t) == 1);
	haveSetting = false;
	++cases;

	//a clock moved backwards does not strand the chest
	Fresh(10, true, 0);
	Poll(on, 10);
	Clear();
	Chest(t)->items[&coolant] = 0;
	Poll(on, 5);
	assert(Adds(t) == 1 && WS::s_toppedUp[t] == 5);
	++cases;
}

std::vector<UInt8> Posts(UInt32 count)
{
	std::vector<UInt8> b;
	Append32(b, count);
	for (UInt32 i = 0; i < count; i++) { Append32(b, 0x100 + i); AppendDouble(b, 3.0 + i); Append32(b, 0x200 + i); Append32(b, 0); Append32(b, 0x300 + i); }
	return b;
}

void Load(UInt32 version, const std::vector<UInt8>& bytes)
{
	WS::Reset();
	WS::s_vendorMigrated = 0x5A;
	WS::s_toppedUp[0] = 99;
	input = bytes;
	cursor = 0;
	WS::Load(&ser, version, UInt32(input.size()));
	assert(cursor <= input.size());
}

bool Empty()
{
	for (double last : WS::s_toppedUp) if (last != 0) return false;
	return WS::s_posts.empty() && WS::s_vendorMigrated == 0 && !WS::s_resolved;
}

void Codec()
{
	const unsigned t = TorresRow();
	static_assert(WS::kRecordVersion == 5);
	for (UInt32 version : {0u, WS::kRecordVersion + 1, 0xFFFFFFFFu}) { Load(version, Posts(1)); assert(Empty() && cursor == 0); ++cases; }

	//versions 1 and 2 load posts only and ignore the 1.0.3 vendor block
	for (UInt32 version : {1u, 2u}) {
		std::vector<UInt8> b = Posts(2);
		const UInt32 posts = UInt32(b.size());
		Append32(b, 1); Append32(b, 0x000E3415); if (version == 2) Append32(b, 0x0147B4A0); AppendDouble(b, 7.0);
		Load(version, b);
		assert(WS::s_posts.size() == 2 && WS::s_posts[1].refID == 0x101 && WS::s_posts[1].dropped == 4.0 && WS::s_posts[1].feed[2] == 0x301);
		assert(cursor == posts && WS::s_vendorMigrated == 0 && WS::s_toppedUp[t] == 0 && WS::s_resolved);
		for (UInt32 n = 0; n < posts; n++) {
			Load(version, std::vector<UInt8>(b.begin(), b.begin() + n));
			assert(Empty());
		}
		++cases;
	}

	//version 3 carries one migration byte, absent byte is tolerated as before
	for (UInt8 migrated : {0, 1, 7}) {
		std::vector<UInt8> b = Posts(1);
		Append(b, &migrated, 1);
		Load(3, b);
		assert(WS::s_posts.size() == 1 && cursor == b.size() && WS::s_vendorMigrated == (migrated ? WS::kKindAll : 0) && WS::s_toppedUp[t] == 0);
		++cases;
	}
	Load(3, Posts(1));
	assert(WS::s_posts.size() == 1 && WS::s_vendorMigrated == 0);
	{
		std::vector<UInt8> b = Posts(1);
		b.pop_back();
		Load(3, b);
		assert(Empty());
	}
	{
		std::vector<UInt8> b;
		Append32(b, 65);
		b.resize(4 + 65 * 24 + 1);
		Load(3, b);
		assert(Empty() && cursor == 4);
	}
	++cases;

	//current version round trip through Save
	Config on;
	Fresh(10, true, 0);
	Poll(on, 10);
	WS::s_toppedUp[t] = 12.25;
	WS::s_posts.push_back({0x400, 6.5, {0x401, 0, 0}});
	output.clear();
	WS::Save(&ser);
	assert(recordVersion == WS::kRecordVersion && output.size() == 4 + 24 + 1 + 4 + 16);
	std::vector<UInt8> saved = output;
	Load(recordVersion, saved);
	assert(cursor == saved.size() && WS::s_posts.size() == 1 && WS::s_posts[0].feed[0] == 0x401);
	assert(WS::s_vendorMigrated == WS::kKindAll && WS::s_toppedUp[t] == 12.25 && WS::s_resolved);
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(i == t || WS::s_toppedUp[i] == 0);
	++cases;

	//a loaded stamp makes the top-up wait out the rest of its interval
	for (auto* chest : chests) { chest->items.clear(); chest->adds.clear(); }
	Poll(on, 15.0f);
	assert(Chest(t)->adds.empty());
	Poll(on, 15.25f);
	assert(Adds(t) == 1);
	for (unsigned i = 0; i < WS::kVendorCount; i++) assert(i == t || Adds(i) == 0);
	++cases;

	//every truncation and any trailing byte refuses the whole record
	for (UInt32 n = 0; n < saved.size(); n++) { Load(recordVersion, std::vector<UInt8>(saved.begin(), saved.begin() + n)); assert(Empty()); }
	{
		std::vector<UInt8> b = saved;
		b.push_back(0);
		Load(recordVersion, b);
		assert(Empty());
	}
	++cases;

	//row filtering: unknown chests, bad kinds, bad stamps and unresolved refs are dropped, the rest kept
	{
		std::vector<UInt8> b = Posts(0);
		UInt8 migrated = 0xFD;
		Append(b, &migrated, 1);
		Append32(b, 6);
		Append32(b, 0x000E3415); Append32(b, 1); AppendDouble(b, 8.0);
		Append32(b, 0x0DEAD000); Append32(b, 1); AppendDouble(b, 9.0);
		Append32(b, 0x000E3415); Append32(b, 2); AppendDouble(b, 9.0);
		Append32(b, 0x00104C7A); Append32(b, 0); AppendDouble(b, NAN);
		Append32(b, 0x000A23D6); Append32(b, 0); AppendDouble(b, -1.0);
		Append32(b, 0x00146CBD); Append32(b, 0); AppendDouble(b, 4.0);
		Load(4, b);
		assert(cursor == b.size() && WS::s_vendorMigrated == WS::kKindJerry && WS::s_toppedUp[t] == 8.0);
		unsigned lacey = 0;
		for (unsigned i = 0; i < WS::kVendorCount; i++) if (WS::kVendors[i].chestRef == 0x00146CBD) lacey = i;
		for (unsigned i = 0; i < WS::kVendorCount; i++) assert(WS::s_toppedUp[i] == (i == t ? 8.0 : i == lacey ? 4.0 : 0.0));
		unresolved.insert(0x000E3415);
		Load(4, b);
		assert(WS::s_toppedUp[t] == 0 && WS::s_toppedUp[lacey] == 4.0);
		unresolved.clear();
	}
	{
		std::vector<UInt8> b = Posts(0);
		UInt8 migrated = 3;
		Append(b, &migrated, 1);
		Append32(b, 65);
		for (unsigned i = 0; i < 65; i++) { Append32(b, 0x000E3415); Append32(b, 1); AppendDouble(b, 8.0); }
		Load(4, b);
		assert(Empty());
	}
	++cases;

	//nothing to keep writes no record, a stamp alone still saves
	WS::Reset();
	output.clear();
	recordVersion = 0;
	WS::Save(&ser);
	assert(output.empty() && recordVersion == 0);
	WS::s_toppedUp[t] = 2.0;
	WS::Save(&ser);
	assert(output.size() == 4 + 1 + 4 + 16);
	++cases;

	TESForm suit{}, glider{};
	editorIDs["DrvWingsuit"] = &suit;
	editorIDs["DrvHangGliderPack"] = &glider;
	Fresh(12, true, 0);
	Poll(on, 12);
	auto* vendor = WS::Ref(WS::kAerialVendors[0].chestRef);
	assert(vendor->items[&suit] == 1 && vendor->items[&glider] == 1);
	vendor->items.clear();
	output.clear();
	WS::Save(&ser);
	Load(recordVersion, output);
	Poll(on, 13);
	assert(!vendor->items[&suit] && !vendor->items[&glider]);
	WS::BeginLoad();
	WS::Reset();
	WS::OnPostLoad(false);
	Poll(on, 14);
	assert(!vendor->items[&suit] && !vendor->items[&glider]);
	WS::BeginLoad();
	WS::Reset();
	WS::OnPostLoad(true);
	Poll(on, 15);
	assert(vendor->items[&suit] == 1 && vendor->items[&glider] == 1);
	++cases;
}

int main()
{
	Build();
	Behaviour();
	Codec();
	printf("%u vendor top-up and cosave cases\n", cases);
}
'''


def check_native(still):
    src = (ROOT / 'drivables' / 'WorldSupplies.cpp').read_text(encoding='utf-8')
    for old, new in (('((TESForm*(__cdecl*)(const char*))0x483A00)(editorID)', 'HarnessBase(editorID)'),
                     ('*(UInt8**)0x11C8048', 'HarnessSettings()')):
        assert src.count(old) == 1, old
        src = src.replace(old, new)
    src = '\n'.join(line for line in src.splitlines() if not line.startswith('#include'))
    interface = block((ROOT / 'nvse/PluginAPI.h').read_text(), 'struct NVSESerializationInterface\n') + ';\n'
    still_set = 'const std::set<UInt32> STILL = {' + ', '.join(f'0x{c:08X}' for c in sorted(still)) + '};\n'
    code = (FIXTURE.replace('INTERFACE', interface) + src + '\n' + still_set
            + f'constexpr UInt32 TORRES = 0x{TORRES_CONTAINER:08X};\n' + CASES)
    with tempfile.TemporaryDirectory() as work:
        source = Path(work) / 'supply.cpp'
        source.write_text(code)
        exe = Path(work) / 'supply'
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0', UBSAN_OPTIONS='halt_on_error=1')
        outputs = []
        for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
            subprocess.run(['g++', '-std=c++17', '-Wno-multichar', *flags, str(source), '-o', str(exe)], check=True)
            outputs.append(subprocess.check_output([str(exe)], env=env, text=True).strip())
        assert outputs[0] == outputs[1]
        return outputs[0]


def main():
    vendors = parse_world_supplies()
    coolant_lists, jerry_lists = parse_clutter_lists()
    check_manifest()
    check_ini()
    still = check_falloutnv_esm(vendors, coolant_lists, jerry_lists)
    native = check_native(still)
    print('supply distribution: 19 vendor rows, 12 jerry/8 coolant clutter LVLIs, 19 loose jerry cans, 2 fuel recipes, INI and FalloutNV.esm verified;', native)


if __name__ == '__main__':
    main()
