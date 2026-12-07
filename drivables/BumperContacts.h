#pragma once

class TESObjectREFR;
namespace BumperContact { struct Binding; }
namespace HullStrike {
	class Queue;
}

namespace Drivables::BumperContacts
{
	TESObjectREFR* ResolveCurrent(const BumperContact::Binding& binding);
	HullStrike::Queue& Strikes();
	HullStrike::Queue& ForeignHits();
	void InitHooks();
	void Bind(TESObjectREFR* vehicle);
	void Forget(unsigned refID);
	void Reset();
	void Update();
}
