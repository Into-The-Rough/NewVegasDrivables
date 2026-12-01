#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleRootPose.h"
#include "SceneApi.h"

namespace Drivables
{
	UInt8* VehicleRootPose::Stage(Actor* veh, float yaw)
	{
		NiNode* node = veh->GetRefNiNode();
		if (!node) return nullptr;
		//same native matrix/translate stores, no scene publication here
		((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(
			&node->m_transformLocal.rotate, yaw);
		((void(__thiscall*)(NiNode*, const NiVector3*))kAddr_NiNodeSetLocalTranslate)(node, &veh->position);
		return (UInt8*)node;
	}

	void SyncVehicleNode(Actor* veh, float yaw)
	{
		UInt8* node = VehicleRootPose::Stage(veh, yaw);
		if (!node) return;
		UpdateSceneObject(node);
	}
}
