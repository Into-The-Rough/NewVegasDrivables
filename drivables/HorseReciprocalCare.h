#pragma once

namespace Drivables::HorseReciprocalCare
{
	enum class Status { Waiting, Playing, Withdrawing, Completed, Cancelled, Failed };
	struct Sample { Status status; float phase; bool contact; };
	bool Begin(unsigned horse, bool left, bool enjoyed);
	Sample Update(float dt);
	void Withdraw();
	void Stop();
	bool Busy();
}
