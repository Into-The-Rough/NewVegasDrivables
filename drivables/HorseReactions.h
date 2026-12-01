#pragma once
namespace Drivables::HorseReactions
{
	bool Busy(unsigned horseID);
	bool SocialReady(unsigned horseID);
	void Touch(unsigned horseID);
	void StandingContact(unsigned horseID, bool brushing = false);
	void Greet(unsigned horseID);
	void Frighten(unsigned horseID, float strength);
	bool MovingPat(unsigned horseID, unsigned riderID);
	bool Reassuring(unsigned horseID);
	void Update(float dt, bool gameplay);
	void Reset();
}
