#pragma once

namespace Drivables::LoadingCapture
{
	//dev aid: while a DrivablesCaptures folder exists beside the exe, loading screens are saved there as jpg
	//and every change of the loading menu's shown screen is logged
	void OnFramePresent(bool loading);
}
