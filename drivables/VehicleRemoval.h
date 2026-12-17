#pragma once
#include <cstdint>

namespace Drivables {
	//destruction and scrapping can call back into one another on the main thread
	class VehicleRemoval {
		static inline VehicleRemoval* s_top = nullptr;
		VehicleRemoval* previous;
		uint32_t id;

	public:
		static bool Active(uint32_t vehicle)
		{
			for (auto* item = s_top; item; item = item->previous)
				if (item->id == vehicle) return true;
			return false;
		}

		explicit VehicleRemoval(uint32_t vehicle) : previous(s_top), id(vehicle) { s_top = this; }

		~VehicleRemoval() { s_top = previous; }

		VehicleRemoval(const VehicleRemoval&) = delete;
		VehicleRemoval& operator=(const VehicleRemoval&) = delete;
	};
}
