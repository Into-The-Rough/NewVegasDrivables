#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

using UInt32 = std::uint32_t;
using UInt8 = std::uint8_t;
#include "../drivables/BoardPickup.h"
#include "../drivables/BoardPlacement.h"
#include "../drivables/CarriedBoard.h"

struct TESForm {
	UInt32 refID{}, typeID{};

	virtual bool GetIsReference() { return false; }
};

struct TESObjectCELL : TESForm {
	TESForm* worldSpace{};

	bool IsAttached() { return true; }
};

template<class T> struct List {
	struct Node {
		T* data{};
		Node* next{};
	};

	Node root{};

	Node* Head() { return &root; }

	void Push(T* value)
	{
		root.next = std::make_unique<Node>(root).release();
		root.data = value;
	}

	~List()
	{
		while (root.next) {
			Node* n = root.next;
			root.next = n->next;
			delete n;
		}
	}
};

struct ScriptVar {
	unsigned id = 1;

	struct {
		UInt32 refID{}, pad{};
	} data;
};

struct ScriptLocals {
	ScriptVar original;
	List<ScriptVar> vars;
	List<ScriptVar>* m_vars = &vars;

	ScriptLocals() { vars.root.data = &original; }
};

struct Script : TESForm {
	ScriptLocals* CreateEventList() { return new ScriptLocals; }
};

struct TESObjectMISC : TESForm {
	struct {
		Script* script{};
	} scriptable;
};

struct ExtraScript {
	Script* script{};
	ScriptLocals* eventList{};

	~ExtraScript() { delete eventList; }
};
struct ExtraDataList;

struct Entry {
	TESForm* type{};
	List<ExtraDataList>* extendData{};
};

struct InvData {
	List<Entry>* objList{};
};

struct ExtraContainerChanges {
	InvData* data{};
};

struct BaseExtraList {
	ExtraScript* ExtraScriptPtr{};
	ExtraContainerChanges* ExtraContainerChangesPtr{};
};

#define GetExtraType(L, T) ((L)->T##Ptr)

struct ExtraDataList : BaseExtraList {
	void Destroy(bool) { delete this; }

	~ExtraDataList() { delete ExtraScriptPtr; }
};

struct NiVector3 {
	float x{}, y{}, z{};
};

struct TESObjectREFR : TESForm {
	bool disabled{}, deleted{};
	TESForm* baseForm{};
	TESObjectCELL* parentCell{};
	NiVector3 position{};
	ExtraDataList extraDataList;

	bool IsDeleted() { return deleted; }

	bool IsTaken() { return deleted; }

	bool GetIsReference() override { return true; }

	bool GetDisabled() { return disabled; }

	bool GetRefNiNode() { return true; }
};

struct PlayerCharacter : TESObjectREFR {
	static PlayerCharacter* GetSingleton();
	void AddItem(TESForm*, ExtraDataList*, int);
	void DropItem(TESForm*, ExtraDataList*, int, NiVector3*, int);
	void DoActivate(TESObjectREFR*, int, bool);
};

struct NVSEEventManagerInterface {
	using Handler = void (*)(void*, void*);
	Handler drop{};

	bool SetNativeEventHandler(const char* name, Handler fn)
	{
		assert(!strcmp(name, "ondrop"));
		drop = fn;
		return true;
	}
};

struct NVSESerializationInterface {
	std::vector<std::uint8_t> data;
	size_t cursor{};
	unsigned type{}, version{};

	bool OpenRecord(unsigned t, unsigned v)
	{
		type = t;
		version = v;
		data.clear();
		return true;
	}

	void WriteRecordData(const void* p, unsigned n)
	{
		auto* b = static_cast<const UInt8*>(p);
		data.insert(data.end(), b, b + n);
	}

	unsigned ReadRecordData(void* p, unsigned n)
	{
		if (cursor + n > data.size()) return 0;
		memcpy(p, data.data() + cursor, n);
		cursor += n;
		return n;
	}

	bool ResolveRefID(UInt32 id, UInt32* mapped)
	{
		*mapped = id;
		return id != 0;
	}
};

struct InterfaceManager {
	UInt32 currentMode = 1;

	static InterfaceManager* GetSingleton();
};

static InterfaceManager ui;

InterfaceManager* InterfaceManager::GetSingleton() { return &ui; }

constexpr unsigned kMenuType_Container = 0x3F0, kMenuType_Barter = 0x41D;
static bool menuVisible[0x500];
#define MENU_VISIBILITY menuVisible

constexpr unsigned kFormType_TESObjectMISC = 31, kFormType_Script = 17;
static PlayerCharacter pc;

PlayerCharacter* PlayerCharacter::GetSingleton() { return &pc; }

static TESObjectCELL cell, farCell;
static Script script;
static TESObjectMISC misc;
static TESForm boardBase;
static TESObjectREFR board1, board2;
static Entry entry;
static List<ExtraDataList> stacks;
static List<Entry> entries;
static InvData data;
static ExtraContainerChanges changes;
static std::map<unsigned, TESForm*> forms;
static std::vector<std::unique_ptr<TESObjectREFR>> worldTokens;
static std::vector<std::unique_ptr<ExtraDataList>> inventoryAllocations;
static bool allow = true, clear = true, held = false, forward = false, moveFails = false, dropOnAdd = false;
static unsigned queued{}, settles{};
static bool shortcutAllowed = true, reloadOnDrop = false, activateFails = false;
static TESObjectREFR* shortcutTarget;
static ExtraDataList* dropAnother;
static NVSEEventManagerInterface events;

template<class R> R CdeclCall(unsigned addr, std::size_t size)
{
	assert(addr == 0x401000 && size == sizeof(ExtraDataList));
	return new ExtraDataList;
}

template<class R> R ThisCall(unsigned addr, ExtraDataList*) { assert(addr == 0x410360); }

template<class R> R ThisCall(unsigned addr, ExtraDataList* list, Script* script)
{
	assert(addr == 0x419ed0);
	list->ExtraScriptPtr = new ExtraScript{script};
}

template<class R> R ThisCall(unsigned addr, TESObjectREFR* r)
{
	assert(addr == 0x574400 || addr == 0x573f40);
	r->disabled = addr == 0x574400;
	if constexpr (!std::is_void_v<R>) return 1;
}

unsigned GetCurrentThreadId() { return 1; }

void Log(const char*, ...) {}

#define __fastcall
using PlaceHook = TESObjectREFR* (*)(void*, void*, TESObjectREFR*, TESForm*, UInt32, TESObjectREFR*, NiVector3*, NiVector3*);
static std::map<unsigned, PlaceHook> hooks;

struct CallDetour {
	unsigned address{};

	bool ReplaceCall(unsigned site, std::uintptr_t target)
	{
		address = site;
		hooks[site] = reinterpret_cast<PlaceHook>(target);
		return true;
	}

	unsigned GetOverwrittenAddr() const { return address; }
};

template<class R> R ThisCall(unsigned addr, void* changes, TESObjectREFR* owner, TESForm* base,
	UInt32 count, TESObjectREFR* existing, NiVector3* position, NiVector3* angle)
{
	assert(changes == &data && count == 1 && !position && !angle && hooks.count(addr));
	assert(owner && base == &misc);
	return existing;
}

namespace Drivables {
	constexpr unsigned kAddr_RefrDisable = 0x574400;

	namespace BoardPickup {
		bool Available(TESObjectREFR* r) { return allow && r && !r->disabled; }
		bool CanUseShortcut() { return shortcutAllowed; }
		TESObjectREFR* ShortcutTarget() { return Available(shortcutTarget) ? shortcutTarget : nullptr; }
	}

	namespace BoardPlacement {
		bool ForwardHeld() { return forward; }

		bool Find(PlayerCharacter*, NiVector3& at, float& yaw, TESObjectREFR*)
		{
			at = {30, 60, 10};
			yaw = 0;
			return clear;
		}

		void QueueRide(TESObjectREFR* r, PlayerCharacter*) { queued = r->refID; }
	}

	namespace PluginFiles {
		UInt8 FullIndex(const char*) { return 12; }
	}

	namespace VehicleAccess {
		void Mounted(UInt32) {}

		bool IsRetained(UInt32) { return true; }
	}

	namespace WorldDistribution {
		void Claim(UInt32) {}
	}

	namespace TrafficLeftovers {
		void Forget(UInt32) {}
	}

	namespace WorldClock {
		bool Held() { return held; }
	}

	namespace VehicleServicePolicy {
		constexpr float kDirectHullHeadingOffset = 1.57079633f;
	}

	namespace OneBody {
		bool Relocate(TESObjectREFR* r, const NiVector3& at, float)
		{
			r->position = at;
			return !moveFails;
		}

		void SettleWhenConfigured(UInt32) { ++settles; }
	}

	void CornerMessage(const char*) {}

	bool SaveLoadWindowOpen() { return false; }

	TESForm* LookupForm(unsigned id)
	{
		auto it = forms.find(id);
		return it == forms.end() ? nullptr : it->second;
	}

	TESObjectREFR* EventReference(void* p) { return static_cast<TESObjectREFR*>(p); }

	void MoveToRefRaw(TESObjectREFR* r, PlayerCharacter* p, float x, float y, float z)
	{
		r->parentCell = p->parentCell;
		r->position = {x + p->position.x, y + p->position.y, z + p->position.z};
	}

	void SetAngleZ(TESObjectREFR*, float, float, float) {}

	void DeleteTemporaryReference(TESObjectREFR* r)
	{
		assert(!r->deleted);
		r->deleted = true;
	}
}

#define CARRIED_BOARD_TEST
#include "../drivables/CarriedBoard.cpp"

static TESObjectREFR* DropItem(ExtraDataList* l, TESObjectREFR* who, bool publish = true)
{
	for (auto* n = stacks.Head(); n; n = n->next)
		if (n->data == l) n->data = nullptr;
	auto token = std::make_unique<TESObjectREFR>();
	token->refID = 0xFF000001 + worldTokens.size();
	token->baseForm = &misc;
	token->parentCell = who->parentCell;
	token->extraDataList.ExtraScriptPtr = l->ExtraScriptPtr;
	l->ExtraScriptPtr = nullptr;
	auto* r = token.get();
	worldTokens.push_back(std::move(token));
	forms[r->refID] = r;
	void* args[] = {who, r};
	if (publish) events.drop(nullptr, args);
	return r;
}

void PlayerCharacter::AddItem(TESForm*, ExtraDataList* l, int n)
{
	assert(n == 1);
	inventoryAllocations.emplace_back(l);
	stacks.Push(l);
	if (dropOnAdd) ::DropItem(l, this);
}

void PlayerCharacter::DropItem(TESForm* form, ExtraDataList* stack, int count, NiVector3* pos, int flags)
{
	assert(form == &misc && count == 1 && !pos && !flags);
	Drivables::CarriedBoard::Use();
	if (dropAnother) {
		::DropItem(dropAnother, this);
		dropAnother = nullptr;
	}
	::DropItem(stack, this);
	if (reloadOnDrop) {
		Drivables::CarriedBoard::OnWorldReset(true);
		Drivables::CarriedBoard::PrepareLoad();
		Drivables::CarriedBoard::OnPostLoad(false);
	}
}

void PlayerCharacter::DoActivate(TESObjectREFR* token, int n, bool)
{
	assert(n == 1);
	if (activateFails) return;
	auto* l = new ExtraDataList;
	l->ExtraScriptPtr = token->extraDataList.ExtraScriptPtr;
	token->extraDataList.ExtraScriptPtr = nullptr;
	token->deleted = true;
	AddItem(&misc, l, 1);
}

int main()
{
	using namespace Drivables;
	namespace B = CarriedBoard;
	script.refID = 0x0c47b4a6;
	script.typeID = kFormType_Script;
	misc.refID = 0x0c47b4a5;
	misc.typeID = kFormType_TESObjectMISC;
	misc.scriptable.script = &script;
	boardBase.refID = 0x0c000aef;
	pc.refID = 0x14;
	pc.parentCell = &cell;
	cell.refID = 23;
	farCell.refID = 24;
	board1.refID = 0x1234;
	board2.refID = 0x1235;
	board1.baseForm = board2.baseForm = &boardBase;
	board1.parentCell = board2.parentCell = &cell;
	for (TESForm* f : std::vector<TESForm*>{&pc, &script, &misc, &board1, &board2}) forms[f->refID] = f;
	entry = {&misc, &stacks};
	entries.root.data = &entry;
	data.objList = &entries;
	changes.data = &data;
	pc.extraDataList.ExtraContainerChangesPtr = &changes;
	assert(!B::Pack(&board1));
	assert(!B::Ready());
	B::Register(&events);
	assert(B::Ready() && hooks.size() == 2);
	allow = false;
	assert(!B::Pack(&board1));
	allow = true;
	assert(B::Pack(&board1) && board1.disabled && !B::Pack(&board1));
	assert(B::Pack(&board2) && board2.disabled);
	auto* bag = B::InventoryToken(&pc, board1.refID);
	assert(bag && bag != B::InventoryToken(&pc, board2.refID));
	for (auto* n = stacks.Head(); n; n = n->next)
		if (n->data == bag) n->data = nullptr;
	B::Update();
	assert(board1.disabled);
	pc.parentCell = &farCell;
	forward = true;
	auto* dropped = DropItem(B::InventoryToken(&pc, board2.refID), &pc);
	void* duplicate[] = {&pc, dropped};
	events.drop(nullptr, duplicate);
	held = true;
	B::Update();
	assert(!queued && board2.disabled);
	NVSESerializationInterface ser;
	B::Save(&ser);
	assert(ser.type == B::kRecordType && ser.version == B::kRecordVersion);
	B::OnWorldReset(true);
	B::PrepareLoad();
	B::Load(&ser, ser.version, ser.data.size());
	B::OnPostLoad(true);
	held = false;
	B::Update();
	assert(!queued && dropped->deleted && !board2.disabled && board2.parentCell == &farCell);
	assert(!B::IsPacked(board2.refID) && B::IsPacked(board1.refID) && settles == 1);
	board2.position.x += 100;
	stacks.Push(bag);
	clear = false;
	auto* refused = DropItem(bag, &pc);
	B::Update();
	assert(refused->deleted && B::InventoryToken(&pc, board1.refID) && board1.disabled);
	clear = true;
	moveFails = true;
	DropItem(B::InventoryToken(&pc, board1.refID), &pc);
	B::Update();
	assert(B::InventoryToken(&pc, board1.refID) && board1.disabled);
	moveFails = false;
	DropItem(B::InventoryToken(&pc, board1.refID), &pc);
	B::Update();
	assert(!board1.disabled && board1.parentCell == &farCell && queued == board1.refID);
	dropOnAdd = true;
	assert(B::Pack(&board1));
	dropOnAdd = false;
	assert(board1.disabled && B::IsPacked(board1.refID));
	B::OnWorldReset(true);
	B::PrepareLoad();
	B::OnPostLoad(false);
	B::Update();
	assert(!board1.disabled && !B::IsPacked(board1.refID));

	assert(B::Pack(&board1) && B::Pack(&board2));
	auto* a = DropItem(B::InventoryToken(&pc, board1.refID), &pc, false);
	auto* b = DropItem(B::InventoryToken(&pc, board2.refID), &pc, false);
	auto bulk = hooks.at(0x4c5ac0);
	TESObjectREFR npc;
	npc.parentCell = pc.parentCell;
	for (auto [site, hook] : hooks) assert(hook(&data, nullptr, &npc, &misc, 1, a, nullptr, nullptr) == a);
	B::Update();
	assert(board1.disabled && board2.disabled && !a->deleted && !b->deleted);
	assert(bulk(&data, nullptr, &pc, &misc, 1, a, nullptr, nullptr) == a);
	assert(bulk(&data, nullptr, &pc, &misc, 1, b, nullptr, nullptr) == b);
	void* last[] = {&pc, b};
	events.drop(nullptr, last);
	B::Update();
	assert(!board1.disabled && board2.disabled);
	assert(clear);
	B::Update();
	assert(board2.disabled && B::InventoryToken(&pc, board2.refID));
	B::Update();
	assert(!B::IsPacked(board1.refID) && B::IsPacked(board2.refID));
	forward = false;
	queued = 0;
	shortcutAllowed = false;
	shortcutTarget = &board1;
	B::Use();
	assert(!board1.disabled && B::InventoryToken(&pc, board2.refID));
	shortcutAllowed = true;
	B::Use();
	assert(board1.disabled && B::IsPacked(board1.refID) && B::InventoryToken(&pc, board1.refID));
	shortcutTarget = nullptr;

	//the newer board has the first stack in the pip-boy
	auto* high = B::InventoryToken(&pc, board2.refID);
	auto* head = stacks.Head();
	for (auto* n = head; n; n = n->next) {
		if (n->data == high) {
			std::swap(head->data, n->data);
			break;
		}
	}
	assert(head->data == high);
	B::Use();
	assert(!B::InventoryToken(&pc, board1.refID) && B::InventoryToken(&pc, board2.refID) == high);
	B::Update();
	assert(queued == board1.refID && !board1.disabled && board2.disabled);

	//a token in another container stays there
	for (auto* n = head; n; n = n->next) {
		if (n->data == high) n->data = nullptr;
	}
	auto dropsBefore = worldTokens.size();
	B::Use();
	assert(worldTokens.size() == dropsBefore && board2.disabled);
	stacks.Push(high);
	queued = 0;
	clear = false;
	B::Use();
	B::Update();
	assert(!queued && board2.disabled && B::InventoryToken(&pc, board2.refID));
	clear = true;
	board1.position.x += 100;

	//a nested native drop may finish before the board the player chose
	assert(B::Pack(&board1));
	dropAnother = B::InventoryToken(&pc, board2.refID);
	B::Use();
	B::Update();
	assert(!queued && !board2.disabled && board1.disabled);
	board2.position.x += 100;
	B::Update();
	assert(queued == board1.refID && !board1.disabled && !board2.disabled);
	assert(B::Pack(&board1));
	queued = 0;
	reloadOnDrop = true;
	B::Use();
	B::Update();
	assert(!queued && !board1.disabled);

	reloadOnDrop = false;
	B::ClearPersistent(false);
	board1.disabled = board2.disabled = false;
	board1.position = board2.position = {500, 500, 0};
	queued = 0;
	assert(B::Pack(&board1) && B::Pack(&board2));
	auto take = [](UInt32 id) {
		auto* l = B::InventoryToken(&pc, id);
		assert(l);
		for (auto* n = stacks.Head(); n; n = n->next)
			if (n->data == l) n->data = nullptr;
		return l;
	};
	auto reload = [](NVSESerializationInterface& saved, unsigned version) {
		saved.cursor = 0;
		B::OnWorldReset(true);
		B::PrepareLoad();
		B::Load(&saved, version, saved.data.size());
		B::OnPostLoad(true);
	};

	//a script takes the item during a menu that is no trade, the board waits for it
	ui.currentMode = 2;
	B::Update();
	auto* taken = take(board1.refID);
	ui.currentMode = 1;
	for (int i = 0; i < 300; ++i) B::Update();
	assert(board1.disabled && B::IsPacked(board1.refID));
	stacks.Push(taken);

	//sold in a barter menu with no clear place by the player: it stays packed and the wait survives a save
	ui.currentMode = 2;
	menuVisible[kMenuType_Barter] = true;
	B::Update();
	take(board1.refID);
	menuVisible[kMenuType_Barter] = false;
	B::Update();
	assert(board1.disabled);
	ui.currentMode = 1;
	clear = false;
	B::Update();
	assert(board1.disabled && B::IsPacked(board1.refID));
	NVSESerializationInterface waiting;
	B::Save(&waiting);
	assert(waiting.version == B::kRecordVersion);
	reload(waiting, waiting.version);
	assert(B::IsPacked(board1.refID) && B::IsPacked(board2.refID));
	clear = true;
	B::Update();
	assert(!board1.disabled && !B::IsPacked(board1.refID) && board1.parentCell == pc.parentCell);
	assert(board2.disabled && B::IsPacked(board2.refID) && !queued);
	for (int i = 0; i < 300; ++i) B::Update();
	assert(board2.disabled && B::IsPacked(board2.refID));
	board1.position.x += 100;

	//stored in a container and taken back before it could be put down, it stays packed
	ui.currentMode = 2;
	menuVisible[kMenuType_Container] = true;
	B::Update();
	auto* stored = take(board2.refID);
	ui.currentMode = 1;
	menuVisible[kMenuType_Container] = false;
	clear = false;
	B::Update();
	assert(board2.disabled && B::IsPacked(board2.refID));
	stacks.Push(stored);
	clear = true;
	for (int i = 0; i < 300; ++i) B::Update();
	assert(board2.disabled && B::IsPacked(board2.refID) && B::InventoryToken(&pc, board2.refID));

	//a drop made while a container menu is up that finds no place and stays on the ground is no trade
	ui.currentMode = 2;
	menuVisible[kMenuType_Container] = true;
	B::Update();
	auto* grounded = DropItem(B::InventoryToken(&pc, board2.refID), &pc);
	ui.currentMode = 1;
	menuVisible[kMenuType_Container] = false;
	clear = false;
	activateFails = true;
	B::Update();
	clear = true;
	activateFails = false;
	for (int i = 0; i < 300; ++i) B::Update();
	assert(board2.disabled && B::IsPacked(board2.refID) && !grounded->deleted);

	//a record written before strays were saved still loads
	NVSESerializationInterface old;
	UInt32 header[] = {1, 0, board2.refID};
	old.WriteRecordData(header, sizeof(header));
	reload(old, 1);
	assert(B::IsPacked(board2.refID) && !B::IsPacked(board1.refID));
	old.data.push_back(0);
	reload(old, 1);
	assert(!B::IsPacked(board2.refID));
}
