#pragma once

namespace Drivables::OwbHoverBike
{
	void Bind();
	void Reset();
	bool Completed();
	bool Place(unsigned refID, unsigned parentID);
}
