#pragma once

class Actor;

//the census kinds of DrivablesTraffic.ini [CensusKinds], in file order, the first matching row names a placement's kind.
//a row may be limited to worldspaces in [CensusKindWorlds], outside them it does not match
namespace Drivables::CensusKinds {
	constexpr int kUnrecognised = -1;
	//the rows used when the ini has no [CensusKinds] section
	constexpr const char* kDefaultRows = "NCR=000A46E7\n"
										 "Legion=000EE68A\n"
										 "Khans=000E78C5\n"
										 "Fiends=000EF323\n"
										 "Jackals=00168992\n"
										 "Vipers=0015F16E\n"
										 "PowderGangers=00101F42\n"
										 "Scorpions=000F7A4E\n"
										 "GunRunners=000E6050\n"
										 "Civilian=00152E91,0016ACA6,001789EE,000FED1D,0013F8B6,0013F89B\n";
	constexpr const char* kDefaultCivilianKinds = "Civilian";

	void ReadSettings(const char* path);
	int Count();
	const char* Name(int kind);
	//rides from the world's rider pool, never as the placement itself
	bool Civilian(int kind);
	int Of(Actor* actor, unsigned worldID);
}
