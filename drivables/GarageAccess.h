#pragma once
#include <cstdint>

namespace Drivables::GarageAccess {
	struct View {
		bool visible = false, allowed = false, offers = false;
		char action[24]{}, status[160]{};
	};

	bool Debug();
	View Snapshot(uint32_t base, uint32_t ref = 0);
	//order takes catalogue row j as j and owned vehicle i as count + i, owners[i] == count lists it nowhere
	uint32_t Arrange(const View* catalogue, uint32_t count, const uint32_t* owners, uint32_t owned, uint32_t* order);
	uint32_t Deliver(uint32_t base, uint32_t ref, const char** failure);
	//an owned vehicle still out in the world gets the on-screen marker in place of a delivery
	bool Locate(uint32_t ref);
}
