#pragma once

class PlayerCharacter;
class TESObjectREFR;
namespace Drivables::SceneQueries { struct Context; }

namespace Drivables::DeckCameraDiagnostics
{
	struct Frame
	{
		bool flight;
		const float (&ground)[4];
		const bool& cameraValid;
		const NiVector3& cameraWorld;
		const NiMatrix33& cameraRotation;
		SceneQueries::Context (*queryContext)();
	};

	void Update(PlayerCharacter* player, TESObjectREFR* vehicle, const Frame& frame);
}
