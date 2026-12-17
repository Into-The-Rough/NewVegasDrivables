#pragma once

#include "internal/netimmerse.h"
#include "Boots.h"
#include "BootProfiles.h"
#include <cmath>

//where a body lies in a car's boot, read from the lid's hinge and the middle of its panel
namespace Drivables::BootBed {
	//units a lying body's middle rests under the middle of the shut lid
	constexpr float kDrop = 17;
	//units behind the bed a body taken out is set down, clear of the tail
	constexpr float kTail = 110;

	struct Frame {
		NiVector3 middle, bed, fore, side, up;
		float reach = 0;
		bool holdsBody = false;
	};

	inline bool Find(TESObjectREFR* vehicle, Frame& out)
	{
		const BootProfiles::Profile* profile = nullptr;
		NiAVObject* lid = Boots::LidNode(vehicle, &profile);
		NiAVObject* parent = lid ? lid->m_parent : nullptr;
		if (!parent || !profile) return false;
		const NiTransform& world = parent->m_transformWorld;
		const NiVector3& hinge = lid->LocalTranslate();
		//the lid's rotation is identity while shut, so its panel's middle is the hinge plus the profile's offset
		float local[3] = {hinge.x + profile->offset[0], hinge.y + profile->offset[1], hinge.z + profile->offset[2]};
		for (unsigned i = 0; i < 3; ++i) {
			(&out.fore.x)[i] = world.rotate.cr[i][0];
			(&out.side.x)[i] = world.rotate.cr[i][1];
			(&out.up.x)[i] = world.rotate.cr[i][2];
			(&out.middle.x)[i] = (&world.translate.x)[i] + world.scale * (world.rotate.cr[i][0] * local[0] + world.rotate.cr[i][1] * local[1] + world.rotate.cr[i][2] * local[2]);
			(&out.bed.x)[i] = (&out.middle.x)[i] - (&out.up.x)[i] * kDrop * world.scale;
		}
		out.reach = profile->fullDamageHalfWidth;
		out.holdsBody = profile->holdsBody;
		return std::isfinite(out.bed.x) && std::isfinite(out.bed.y) && std::isfinite(out.bed.z);
	}

	inline NiVector3 Offset(const Frame& frame, float fore, float side, float up)
	{
		return {frame.bed.x + frame.fore.x * fore + frame.side.x * side + frame.up.x * up,
			frame.bed.y + frame.fore.y * fore + frame.side.y * side + frame.up.y * up,
			frame.bed.z + frame.fore.z * fore + frame.side.z * side + frame.up.z * up};
	}

	//the sight line passes through the boot
	inline bool Aimed(const Frame& frame, const NiVector3& origin, const NiVector3& direction)
	{
		float dx = frame.middle.x - origin.x, dy = frame.middle.y - origin.y, dz = frame.middle.z - origin.z;
		float along = dx * direction.x + dy * direction.y + dz * direction.z;
		if (!std::isfinite(along) || along <= 0) return false;
		float off = dx * dx + dy * dy + dz * dz - along * along;
		return off <= frame.reach * frame.reach;
	}
}
