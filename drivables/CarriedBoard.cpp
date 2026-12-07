#ifndef CARRIED_BOARD_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameScript.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "BoardPickup.h"
#include "BoardPlacement.h"
#include "EventReference.h"
#include "HudApi.h"
#include "Log.h"
#include "OneBody.h"
#include "PluginFiles.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "TrafficLeftovers.h"
#include "VehicleAccess.h"
#include "VehicleServicePolicy.h"
#include "WorldClock.h"
#include "WorldDistribution.h"
#endif
#include "CarriedBoard.h"
#include "HorseOwnershipPolicy.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <vector>

namespace Drivables::CarriedBoard {
	constexpr UInt32 kItem = 0x47B4A5, kScript = 0x47B4A6;
	constexpr UInt32 kCapacity = 4096;
	//frames between tries at putting a stray board down
	constexpr UInt32 kStrayRetry = 120;

	struct Drop {
		UInt32 token, cell;
		bool ride;
	};

	struct State {
		std::set<UInt32> boards;
		std::vector<Drop> drops;
		//packed boards whose item left the player through a container or barter menu
		std::vector<UInt32> strays;
	};

	static State s_state, s_beforeLoad;
	static HorseOwnershipPolicy::LoadState s_load;
	static UInt32 s_epoch, s_prefix, s_mainThread, s_lastPlaced, s_strayWait;
	static bool s_ready, s_loading, s_busy, s_installed;
	//the packed boards the player carried when the open menus came up, and whether a container or barter menu showed
	static std::set<UInt32> s_carried;
	static bool s_menu, s_traded;

	struct Guard {
		Guard() { s_busy = true; }

		~Guard() { s_busy = false; }
	};

	static bool Current(UInt32 epoch)
	{
		return epoch == s_epoch && !s_loading && !SaveLoadWindowOpen();
	}

	static TESObjectREFR* Ref(UInt32 id, UInt32 base)
	{
		TESForm* form = LookupForm(id);
		auto* ref = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
		return ref && !ref->IsDeleted() && ref->baseForm && ref->baseForm->refID == (s_prefix | base) ? ref : nullptr;
	}

	static ScriptVar* BoardLocal(BaseExtraList* list)
	{
		auto* extra = list ? GetExtraType(list, ExtraScript) : nullptr;
		if (!extra || !extra->script || extra->script->refID != (s_prefix | kScript)) return nullptr;
		auto* locals = extra->eventList;
		auto* first = locals && locals->m_vars ? locals->m_vars->Head()->data : nullptr;
		return first && first->id == 1 ? first : nullptr;
	}

	//visit returns true to stop
	template<class Visit>
	static void EachToken(PlayerCharacter* pc, Visit visit)
	{
		auto* extra = pc ? GetExtraType(&pc->extraDataList, ExtraContainerChanges) : nullptr;
		auto* list = extra && extra->data ? extra->data->objList : nullptr;
		for (auto* node = list ? list->Head() : nullptr; node; node = node->next) {
			auto* entry = node->data;
			if (!entry || !entry->type || entry->type->refID != (s_prefix | kItem) || !entry->extendData) continue;
			for (auto* stack = entry->extendData->Head(); stack; stack = stack->next) {
				auto* var = BoardLocal(stack->data);
				if (var && var->data.refID && visit(stack->data, var->data.refID)) return;
			}
		}
	}

	static ExtraDataList* InventoryToken(PlayerCharacter* pc, UInt32 board)
	{
		ExtraDataList* chosen = nullptr;
		UInt32 lowest = 0;
		EachToken(pc, [&](ExtraDataList* stack, UInt32 id) {
			if (id == board) {
				chosen = stack;
				return true;
			}
			if (!board && (!chosen || id < lowest) && IsPacked(id)) {
				chosen = stack;
				lowest = id;
			}
			return false;
		});
		return chosen;
	}

	static std::set<UInt32> Carried()
	{
		std::set<UInt32> carried;
		if (!s_state.boards.empty())
			EachToken(PlayerCharacter::GetSingleton(), [&](ExtraDataList*, UInt32 id) {
				if (IsPacked(id)) carried.insert(id);
				return false;
			});
		return carried;
	}

	static ExtraDataList* NewToken(Script* script, UInt32 id)
	{
		//inventorychanges allocates its lists on the game heap and constructs them at 0x410360
		auto* list = CdeclCall<ExtraDataList*>(0x401000, sizeof(ExtraDataList));
		if (!list) return nullptr;
		ThisCall<void>(0x410360, list);
		ThisCall<void>(0x419ED0, list, script);
		auto* extra = GetExtraType(list, ExtraScript);
		if (extra) extra->eventList = script->CreateEventList();
		auto* local = BoardLocal(list);
		if (!local) {
			list->Destroy(true);
			return nullptr;
		}
		local->data.refID = id;
		local->data.pad = 0;
		return list;
	}

	bool Ready()
	{
		return s_ready;
	}

	bool IsPacked(UInt32 id)
	{
		return s_state.boards.count(id) != 0;
	}

	bool Pack(TESObjectREFR* board)
	{
		if (!s_ready || s_busy || !Current(s_epoch) || !BoardPickup::Available(board)) return false;
		UInt32 id = board->refID, epoch = s_epoch;
		if (IsPacked(id) || s_state.boards.size() >= kCapacity) return false;
		TESForm* item = LookupForm(s_prefix | kItem);
		TESForm* script = LookupForm(s_prefix | kScript);
		if (!item || item->typeID != kFormType_TESObjectMISC || !script || script->typeID != kFormType_Script
			|| static_cast<TESObjectMISC*>(item)->scriptable.script != script) return false;
		Guard guard;
		auto* data = NewToken(static_cast<Script*>(script), id);
		if (!data) return false;
		VehicleAccess::Mounted(id);
		board = Current(epoch) ? Ref(id, BoardPickup::kVehicleBase) : nullptr;
		if (!board || !VehicleAccess::IsRetained(id) || !BoardPickup::Available(board)) {
			data->Destroy(true);
			return false;
		}
		s_state.boards.insert(id);
		ThisCall<void>(kAddr_RefrDisable, board);
		board = Current(epoch) ? Ref(id, BoardPickup::kVehicleBase) : nullptr;
		auto* pc = PlayerCharacter::GetSingleton();
		if (!board || !board->GetDisabled() || !pc) {
			if (Current(epoch)) {
				s_state.boards.erase(id);
				if (board && board->GetDisabled()) ThisCall<UInt8>(0x573F40, board);
			}
			data->Destroy(true);
			return false;
		}
		pc->AddItem(item, data, 1);
		if (!Current(epoch)) return false;
		//an onadd handler can immediately move the exact item to another container
		if (!InventoryToken(PlayerCharacter::GetSingleton(), id)) Log("skateboard: %08X left player inventory during pickup", id);
		if (s_lastPlaced == id) s_lastPlaced = 0;
		WorldDistribution::Claim(id);
		TrafficLeftovers::Forget(id);
		Log("skateboard: packed %08X", id);
		CornerMessage("Skateboard packed. Drop it to place it. Hold Move Forward as you drop it to ride.");
		return true;
	}

	void Use()
	{
		UInt32 epoch = s_epoch;
		if (!s_ready || s_busy || !Current(epoch) || WorldClock::Held() || !s_state.drops.empty() || !BoardPickup::CanUseShortcut()) return;
		if (auto* target = BoardPickup::ShortcutTarget()) {
			Pack(target);
			return;
		}
		auto* pc = PlayerCharacter::GetSingleton();
		auto* item = LookupForm(s_prefix | kItem);
		auto* stack = InventoryToken(pc, 0);
		auto* local = BoardLocal(stack);
		if (!pc || !item || !local) {
			CornerMessage("No skateboard in your inventory.");
			return;
		}
		UInt32 id = local->data.refID;
		Guard guard;
		//the pip-boy uses dropitem with the selected singleton's extra list
		pc->DropItem(item, stack, 1, nullptr, 0);
		if (!Current(epoch)) return;
		for (auto& drop : s_state.drops) {
			auto* ref = Ref(drop.token, kItem);
			auto* dropped = ref ? BoardLocal(&ref->extraDataList) : nullptr;
			if (dropped && dropped->data.refID == id) {
				drop.ride = true;
				return;
			}
		}
	}

	static void QueueDrop(TESObjectREFR* token, UInt32 cell, bool ride)
	{
		if (!token || !token->baseForm || token->baseForm->refID != (s_prefix | kItem)
			|| (token->refID >> 24) != 0xFF || s_state.drops.size() >= kCapacity) return;
		if (std::any_of(s_state.drops.begin(), s_state.drops.end(), [token](const Drop& d) { return d.token == token->refID; })) return;
		s_state.drops.push_back({token->refID, cell, ride});
	}

	static void Dropped(void*, void* parameters)
	{
		if (!s_ready || GetCurrentThreadId() != s_mainThread || !Current(s_epoch)) return;
		auto** args = static_cast<void**>(parameters);
		auto* pc = PlayerCharacter::GetSingleton();
		if (!pc || !args || args[0] != pc || !pc->parentCell) return;
		auto* token = EventReference(args[1]);
		if (token && token->baseForm && token->baseForm->refID == (s_prefix | kItem))
			QueueDrop(token, pc->parentCell->refID, BoardPlacement::ForwardHeld());
	}

	template<UInt32 site>
	class DropSite {
		static inline CallDetour detour;

		//removeitem's individual world placements receive the dropper and base before any script locals move
		static TESObjectREFR* __fastcall Hook(void* changes, void*, TESObjectREFR* owner, TESForm* base, UInt32 count,
			TESObjectREFR* existing, NiVector3* position, NiVector3* angle)
		{
			UInt32 epoch = 0, cell = 0;
			bool ride = false;
			if (GetCurrentThreadId() == s_mainThread && s_ready && base && base->refID == (s_prefix | kItem)
				&& owner && owner == PlayerCharacter::GetSingleton() && owner->parentCell && Current(s_epoch)) {
				epoch = s_epoch;
				cell = owner->parentCell->refID;
				ride = BoardPlacement::ForwardHeld();
			}
			auto* token = ThisCall<TESObjectREFR*>(detour.GetOverwrittenAddr(), changes, owner, base, count, existing, position, angle);
			if (cell && Current(epoch)) QueueDrop(token, cell, ride);
			return token;
		}

	public:
		static bool Install() { return detour.ReplaceCall(site, reinterpret_cast<std::uintptr_t>(Hook)); }
	};

	static bool InstallDropSites()
	{
		//pip-boy quantity drops pass a null selected list and place each singleton as a new or persistent reference
		return DropSite<0x4C5AC0>::Install() && DropSite<0x4C5DCF>::Install();
	}

	void Register(NVSEEventManagerInterface* events)
	{
		if (s_installed || !events) return;
		UInt8 index = PluginFiles::FullIndex("New Vegas Drivables.esm");
		if (index == 0xFF) return;
		s_prefix = static_cast<UInt32>(index) << 24;
		auto* item = LookupForm(s_prefix | kItem);
		auto* script = LookupForm(s_prefix | kScript);
		if (!item || item->typeID != kFormType_TESObjectMISC || !script || script->typeID != kFormType_Script
			|| static_cast<TESObjectMISC*>(item)->scriptable.script != script) {
			Log("skateboard: carried item or its script unavailable");
			return;
		}
		s_mainThread = GetCurrentThreadId();
		s_installed = true;
		s_ready = events->SetNativeEventHandler("ondrop", Dropped) && InstallDropSites();
		Log("skateboard: player drop and individual world placements %s", s_ready ? "ready" : "unavailable");
	}

	static bool Place(UInt32 id, PlayerCharacter* pc, const NiVector3& at, float yaw, UInt32 epoch)
	{
		auto current = [=]() {
			return Current(epoch) && IsPacked(id) ? Ref(id, BoardPickup::kVehicleBase) : nullptr;
		};
		auto* board = current();
		if (!board || !board->GetDisabled()) return false;
		UInt32 cell = pc->parentCell->refID;
		MoveToRefRaw(board, pc, at.x - pc->position.x, at.y - pc->position.y, at.z - pc->position.z);
		board = current();
		if (!board || !board->parentCell || !board->parentCell->IsAttached()) return false;
		SetAngleZ(board, 0, 0, yaw - VehicleServicePolicy::kDirectHullHeadingOffset);
		board = current();
		if (!board) return false;
		ThisCall<UInt8>(0x573F40, board);
		board = current();
		if (!board || board->GetDisabled()) return false;
		if (board->GetRefNiNode() && !OneBody::Relocate(board, at, yaw)) return false;
		board = current();
		pc = PlayerCharacter::GetSingleton();
		if (!board || !pc || !pc->parentCell || pc->parentCell->refID != cell || !board->parentCell
			|| (board->parentCell != pc->parentCell && (!pc->parentCell->worldSpace || board->parentCell->worldSpace != pc->parentCell->worldSpace))
			|| !(std::fabs(board->position.x - at.x) <= 2 && std::fabs(board->position.y - at.y) <= 2
				&& std::fabs(board->position.z - at.z) <= 2)) return false;
		OneBody::SettleWhenConfigured(id);
		return current() != nullptr;
	}

	static bool LastBoardAt(const NiVector3& at, TESObjectCELL* cell)
	{
		auto* board = s_lastPlaced ? Ref(s_lastPlaced, BoardPickup::kVehicleBase) : nullptr;
		if (!board || board->GetDisabled() || !board->parentCell || !cell) return false;
		if (board->parentCell != cell && (!cell->worldSpace || cell->worldSpace != board->parentCell->worldSpace)) return false;
		//native enable can publish the transform a frame before the collision shape
		float dx = board->position.x - at.x, dy = board->position.y - at.y;
		return dx * dx + dy * dy < 12.0f * 12.0f && std::fabs(board->position.z - at.z) < 10.0f;
	}

	static void Deploy(const Drop& drop)
	{
		UInt32 epoch = s_epoch;
		auto* token = Ref(drop.token, kItem);
		if (!token || token->IsTaken() || token->GetDisabled() || !token->parentCell) return;
		auto* local = BoardLocal(&token->extraDataList);
		if (!local || !IsPacked(local->data.refID)) return;
		UInt32 id = local->data.refID;
		auto* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell) return;
		NiVector3 at;
		float yaw = 0;
		bool clear = pc->parentCell->refID == drop.cell && BoardPlacement::Find(pc, at, yaw, token);
		if (!Current(epoch)) return;
		pc = PlayerCharacter::GetSingleton();
		bool placed = clear && pc && pc->parentCell && pc->parentCell->refID == drop.cell
			&& !LastBoardAt(at, pc->parentCell) && Place(id, pc, at, yaw, epoch);
		if (!Current(epoch)) return;
		token = Ref(drop.token, kItem);
		local = token ? BoardLocal(&token->extraDataList) : nullptr;
		if (!placed || !token || !local || local->data.refID != id) {
			if (auto* board = Ref(id, BoardPickup::kVehicleBase); board && !board->GetDisabled()) ThisCall<void>(kAddr_RefrDisable, board);
			if (!Current(epoch)) return;
			token = Ref(drop.token, kItem);
			pc = PlayerCharacter::GetSingleton();
			if (token && pc && !token->GetDisabled()) pc->DoActivate(token, 1, false);
			if (!Current(epoch)) return;
			bool returned = InventoryToken(PlayerCharacter::GetSingleton(), id) != nullptr;
			if (!returned) s_carried.erase(id);
			Log("skateboard: placement refused %08X, token %08X returned %d", id, drop.token, returned);
			CornerMessage(returned ? "No clear place for the skateboard. Returned to inventory." : "Skateboard could not deploy. Pick it up to try again.");
			return;
		}
		s_state.boards.erase(id);
		s_lastPlaced = id;
		DeleteTemporaryReference(token);
		if (!Current(epoch)) return;
		Log("skateboard: deployed %08X from %08X, ride %d", id, drop.token, drop.ride);
		if (drop.ride) {
			auto* board = Ref(id, BoardPickup::kVehicleBase);
			pc = PlayerCharacter::GetSingleton();
			if (board && pc) BoardPlacement::QueueRide(board, pc);
		}
	}

	//a board whose item was stored or sold goes down beside the player, a container the game empties would take the
	//board with its item. only the player's own trade is watched, an item a script takes away comes back with the board
	static void Watch()
	{
		auto* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1) {
			if (!s_menu) {
				s_carried = Carried();
				s_menu = true;
				s_traded = false;
			}
			if (MENU_VISIBILITY[kMenuType_Container] || MENU_VISIBILITY[kMenuType_Barter]) s_traded = true;
			return;
		}
		//a drop made in the menus is settled first, it is not a trade
		if (!s_menu || !s_state.drops.empty()) return;
		s_menu = false;
		if (s_traded) {
			std::set<UInt32> carried = Carried();
			for (UInt32 id : s_carried) {
				if (!IsPacked(id) || carried.count(id) || s_state.strays.size() >= kCapacity
					|| std::find(s_state.strays.begin(), s_state.strays.end(), id) != s_state.strays.end()) continue;
				s_state.strays.push_back(id);
				s_strayWait = 0;
				Log("skateboard: %08X left the player's inventory in a trade", id);
			}
		}
		s_carried.clear();
	}

	static bool ReturnStray()
	{
		UInt32 epoch = s_epoch, id = s_state.strays.front();
		auto* pc = PlayerCharacter::GetSingleton();
		auto settle = [&]() {
			s_state.strays.erase(std::remove(s_state.strays.begin(), s_state.strays.end(), id), s_state.strays.end());
		};
		if (!IsPacked(id) || InventoryToken(pc, id)) {
			settle();
			return true;
		}
		if (!pc || !pc->parentCell) return false;
		NiVector3 at;
		float yaw = 0;
		bool clear = BoardPlacement::Find(pc, at, yaw, nullptr);
		if (!Current(epoch)) return false;
		pc = PlayerCharacter::GetSingleton();
		bool placed = clear && pc && pc->parentCell && !LastBoardAt(at, pc->parentCell) && Place(id, pc, at, yaw, epoch);
		if (!Current(epoch)) return false;
		if (!placed) {
			if (auto* board = Ref(id, BoardPickup::kVehicleBase); board && IsPacked(id) && !board->GetDisabled()) ThisCall<void>(kAddr_RefrDisable, board);
			return false;
		}
		s_state.boards.erase(id);
		settle();
		s_lastPlaced = id;
		Log("skateboard: stray %08X put down beside the player", id);
		CornerMessage("A skateboard cannot be stored or sold. It has been put down beside you.");
		return true;
	}

	void Update()
	{
		if (s_busy || !Current(s_epoch)) return;
		Watch();
		if (WorldClock::Held()) return;
		Guard guard;
		if (s_state.drops.empty()) {
			if (s_menu || s_state.strays.empty()) return;
			if (s_strayWait) --s_strayWait;
			else if (!ReturnStray()) s_strayWait = kStrayRetry;
			return;
		}
		UInt32 epoch = s_epoch;
		auto drop = s_state.drops.front();
		Deploy(drop);
		if (epoch == s_epoch) s_state.drops.erase(s_state.drops.begin());
	}

	static void ForgetMenus()
	{
		s_carried.clear();
		s_menu = s_traded = false;
		s_strayWait = 0;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_state.boards.empty() && s_state.drops.empty()) return;
		if (!ser->OpenRecord(kRecordType, kRecordVersion)) return;
		UInt32 count = static_cast<UInt32>(s_state.boards.size()), drops = static_cast<UInt32>(s_state.drops.size());
		UInt32 strays = static_cast<UInt32>(s_state.strays.size());
		ser->WriteRecordData(&count, sizeof(count));
		ser->WriteRecordData(&drops, sizeof(drops));
		for (UInt32 id : s_state.boards) ser->WriteRecordData(&id, sizeof(id));
		for (auto& drop : s_state.drops) {
			ser->WriteRecordData(&drop.token, sizeof(drop.token));
			ser->WriteRecordData(&drop.cell, sizeof(drop.cell));
		}
		ser->WriteRecordData(&strays, sizeof(strays));
		for (UInt32 id : s_state.strays) ser->WriteRecordData(&id, sizeof(id));
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		//version 1 ends after the drops
		if (!s_load.ClaimRecord() || !version || version > kRecordVersion || length < 8) return;
		UInt32 count = 0, drops = 0;
		if (ser->ReadRecordData(&count, sizeof(count)) != sizeof(count) || ser->ReadRecordData(&drops, sizeof(drops)) != sizeof(drops)
			|| count > kCapacity || drops > kCapacity) return;
		UInt32 fixed = 8 + 4 * count + 8 * drops;
		if (version == 1 ? length != fixed : length < fixed + 4) return;
		State restored;
		for (UInt32 i = 0; i < count; ++i) {
			UInt32 id = 0;
			if (ser->ReadRecordData(&id, sizeof(id)) != sizeof(id)) return;
			if (ser->ResolveRefID(id, &id) && id) restored.boards.insert(id);
		}
		for (UInt32 i = 0; i < drops; ++i) {
			Drop drop{};
			if (ser->ReadRecordData(&drop.token, sizeof(drop.token)) != sizeof(drop.token)
				|| ser->ReadRecordData(&drop.cell, sizeof(drop.cell)) != sizeof(drop.cell)) return;
			if (ser->ResolveRefID(drop.token, &drop.token) && drop.token && ser->ResolveRefID(drop.cell, &drop.cell) && drop.cell)
				restored.drops.push_back(drop);
		}
		if (version > 1) {
			UInt32 strays = 0;
			if (ser->ReadRecordData(&strays, sizeof(strays)) != sizeof(strays) || strays > kCapacity || length != fixed + 4 + 4 * strays) return;
			for (UInt32 i = 0; i < strays; ++i) {
				UInt32 id = 0;
				if (ser->ReadRecordData(&id, sizeof(id)) != sizeof(id)) return;
				if (ser->ResolveRefID(id, &id) && restored.boards.count(id)) restored.strays.push_back(id);
			}
		}
		s_state = std::move(restored);
	}

	void PrepareLoad()
	{
		++s_epoch;
		ForgetMenus();
		s_lastPlaced = 0;
		s_loading = true;
		s_load.CallbackStarted();
		s_state = {};
	}

	void OnWorldReset(bool loadingSave)
	{
		++s_epoch;
		ForgetMenus();
		s_lastPlaced = 0;
		s_loading = loadingSave;
		if (loadingSave) {
			s_beforeLoad = s_state;
			s_load.BeginAttempt();
		} else {
			s_beforeLoad = {};
			s_state = {};
			s_load.Reset();
		}
	}

	void OnPostLoad(bool succeeded)
	{
		++s_epoch;
		ForgetMenus();
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) s_state = std::move(s_beforeLoad);
		else if (action == HorseOwnershipPolicy::kLoadFinishClear) s_state = {};
		s_beforeLoad = {};
		s_loading = false;
	}

	void ClearPersistent(bool loadingSave)
	{
		++s_epoch;
		ForgetMenus();
		s_lastPlaced = 0;
		s_state = {};
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_beforeLoad = {};
		s_loading = false;
		s_load.Reset();
	}
}
