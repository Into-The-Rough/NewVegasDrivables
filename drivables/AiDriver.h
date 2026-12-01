#pragma once

class Actor;

namespace Drivables::AiDriver
{
	class State
	{
		UInt32 refID = 0;
		UInt32 identity = 0, baseID = 0;
		bool ghostOwned = false;
		bool ghosted = false;
		bool restrained = false;
		bool released = false;

	public:
		UInt32 RefID() const { return refID; }
		bool Matches(UInt32 id, const Actor* actor) const;
		bool GhostOwned() const { return ghostOwned; }
		bool GhostApplied() const { return ghosted; }
		Actor* OwnedActor() const;
		Actor* Resolve() const;
		void Bind(Actor* actor);
		void ApplyProtection(Actor* actor, bool protect);
		void Restrain(Actor* actor);
		void ReleaseProtection(const char* reason);
		void BeforeSave(bool aiDriving);
		void Reset();
	};
}
