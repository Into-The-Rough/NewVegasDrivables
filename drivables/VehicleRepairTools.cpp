#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleRepairTools.h"
#include "VehicleProfiles.h"
#include "VehicleServiceAccess.h"
#include "VehicleServiceQuery.h"
#include "SceneApi.h"
#include "Racing.h"
#include "Log.h"

namespace Drivables::VehicleRepairTools
{
	static TESForm* Item()
	{
		TESForm* item = LookupForm(SharedVehicleForm(VehicleServicePolicy::kCarRepairToolsLocal));
		return item && item->typeID == kFormType_TESObjectMISC ? item : nullptr;
	}

	void Count(TESObjectREFR* vehicle, const Config& config, int& cargo, int& carried)
	{
		TESForm* item = Item();
		cargo = vehicle && item && HasVehicleStorage(config) ? RefItemCount(vehicle, item) : 0;
		carried = item ? RefItemCount(PlayerCharacter::GetSingleton(), item) : 0;
	}

	bool Repair(TESObjectREFR* vehicle, const Config& config,
		const VehicleServicePolicy::RepairQuote& quote)
	{
		static bool executing = false;
		if (executing || !vehicle || !quote.actionable || quote.toolsUsed < 1 || Racing::Active()) return false;
		struct Guard {
			bool& busy;
			Guard(bool& value) : busy(value) { busy = true; }
			~Guard() { busy = false; }
		} guard(executing);
		auto query = VehicleServiceQuery::Capture(vehicle);
		TESForm* item = Item();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!item || !player) return false;
		UInt32 itemID = item->refID;
		struct Payment {
			TESObjectREFR* source;
			UInt32 id;
			int before, used, paid;
		} payments[2] = {
			{vehicle, vehicle->refID, RefItemCount(vehicle, item), quote.cargoToolsUsed, 0},
			{player, player->refID, RefItemCount(player, item), quote.playerToolsUsed, 0}
		};
		auto current = [&]() {
			return VehicleServiceQuery::Current(query)
				&& PlayerCharacter::GetSingleton() == player
				&& LookupForm(payments[1].id) == player && LookupForm(itemID) == item;
		};
		auto eligible = [&]() {
			Config* found = nullptr;
			return current() && ResolveVehicleServiceRef(query.refID, found) == vehicle
				&& found == &config && (!quote.cargoToolsUsed || HasVehicleStorage(config))
				&& !Racing::Active() && ServiceContextMatches(vehicle)
				&& InteractionKeyPresent(vehicle, config, player, false);
		};
		auto matches = [&]() {
			if (!eligible()) return false;
			VehicleServicePolicy::ServiceSnapshot snapshot;
			if (!BuildVehicleServiceSnapshot(vehicle, config, snapshot) || !eligible()) return false;
			for (const auto& payment : payments)
				if (RefItemCount(payment.source, item) != payment.before - payment.paid) return false;
			//rebuild the pre-payment quote without overflowing large inventory counts
			snapshot.cargoTools = (snapshot.cargoTools > quote.toolsRequired ? quote.toolsRequired : snapshot.cargoTools)
				+ payments[0].paid;
			snapshot.playerTools = (snapshot.playerTools > quote.toolsRequired ? quote.toolsRequired : snapshot.playerTools)
				+ payments[1].paid;
			return VehicleServicePolicy::SameRepairQuote(quote, VehicleServicePolicy::BuildRepairQuote(snapshot));
		};
		bool ready = matches();
		for (auto& payment : payments) {
			if (!ready) break;
			if (!payment.used) continue;
			if (payment.used < 0 || payment.before < payment.used) { ready = false; break; }
			//native removeitem dispatches inventory events before returning
			RefRemoveItem(payment.source, item, payment.used);
			if (!current()) return false;
			int after = RefItemCount(payment.source, item);
			if (after >= payment.before - payment.used && after <= payment.before)
				payment.paid = payment.before - after;
			ready = payment.paid == payment.used && matches();
		}
		bool repaired = ready && RepairVehicleDamage(query.refID, quote.healthRestored);
		if (!repaired) for (const auto& payment : payments) {
			if (!current()) break;
			if (payment.paid && RefItemCount(payment.source, item) == payment.before - payment.paid) {
				//each refund can replace the world; revalidate before touching the next source
				payment.source->AddItem(item, nullptr, payment.paid);
			}
		}
		Log("repair tools: %08X cargo %d player %d health %.1f repaired %u", query.refID,
			quote.cargoToolsUsed, quote.playerToolsUsed, quote.healthRestored, repaired ? 1 : 0);
		return repaired;
	}
}
