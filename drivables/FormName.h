#pragma once
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"

namespace Drivables
{
	//the record's FULL name, the GetName virtual is empty for most base forms
	inline const char* FormFullName(TESForm* form)
	{
		constexpr UInt32 kDynamicCast = 0xEC43FB, kRttiForm = 0x1183028, kRttiFullName = 0x1183158;
		TESFullName* full = form ? CdeclCall<TESFullName*>(kDynamicCast, form, 0, kRttiForm, kRttiFullName, 0) : nullptr;
		return full && full->name.m_data && full->name.m_dataLen ? full->name.m_data : nullptr;
	}
}
