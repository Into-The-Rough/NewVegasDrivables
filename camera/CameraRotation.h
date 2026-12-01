#pragma once

struct NiMatrix33;

namespace Drivables {
	void BlendCameraRotation(const NiMatrix33& from, const NiMatrix33& to, float t, NiMatrix33& out);
}
