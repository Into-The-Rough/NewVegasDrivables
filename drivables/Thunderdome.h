#pragma once

//the stunt arena world inside New Vegas Drivables.esm, reached from F10 and left by RETURN HOME
namespace Drivables::Thunderdome
{
	bool Available();
	bool InArena();
	bool IsWorld(unsigned world);
	bool Go();
	//the first-visit card: waiting while the player stands in the arena unwelcomed, its text once opened
	bool WelcomePending();
	const char* OpenWelcome(bool pad);
	bool WelcomeActive();
	void WelcomeEnded(bool acknowledged, bool postponed);
}
