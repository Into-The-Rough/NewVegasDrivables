#pragma once

class TESObjectREFR;
namespace BumperContact { struct Binding; }

namespace Drivables::BumperContacts
{
	TESObjectREFR* ResolveCurrent(const BumperContact::Binding& binding);
	void InitHooks();
	void Bind(TESObjectREFR* vehicle);
	void Forget(unsigned refID);
	void Reset();
	void Update();
}
