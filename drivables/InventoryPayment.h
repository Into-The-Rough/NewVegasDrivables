#pragma once

#include "VehicleReference.h"
#include "VehicleServiceTransactions.h"

namespace Drivables {
	struct InventoryPayment {
		UInt32 id;
		int amount, taken = 0;

		bool Take(const VehicleReference& player)
		{
			if (!amount) return true;
			auto* ref = player.Get();
			auto* item = LookupForm(id);
			if (!ref || !item) return false;
			int before = RefItemCount(ref, item);
			if (before < amount) return false;
			RefRemoveItem(ref, item, amount);
			ref = player.Get();
			if (!ref) return false;
			taken = before - RefItemCount(ref, LookupForm(id));
			return taken == amount;
		}

		void Restore(const VehicleReference& player) const
		{
			if (taken <= 0) return;
			auto* ref = player.Get();
			auto* item = LookupForm(id);
			if (ref && item) ref->AddItem(item, nullptr, taken > amount ? amount : taken);
		}
	};
}
