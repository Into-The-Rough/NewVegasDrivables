#pragma once

class NiControllerSequence;
class NiAVObject;
struct NiVector3;
struct NiMatrix33;

namespace Drivables::SeatedRootPose
{
	bool Ready(const NiControllerSequence* sequence, const NiAVObject* root);
	bool Root(const NiControllerSequence* sequence, const NiAVObject* root, NiVector3& translate, NiMatrix33& rotate, bool requireClipRoot);
	float Share(const NiControllerSequence* sequence);
}
