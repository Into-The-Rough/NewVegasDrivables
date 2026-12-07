#pragma once

#include <cmath>

namespace Drivables {
	inline float FitShortWorldScale(float worldScale, bool enabled)
	{
		return enabled && worldScale > 0 && worldScale < 1 ? 1.0f : worldScale;
	}

	class DriverSeatScale {
		NiNode* pivot = nullptr;
		float original = 1;
		float written = 1;

	public:
		void Release()
		{
			if (!pivot) return;
			NiNode* released = pivot;
			pivot = nullptr;
			if (released->m_transformLocal.scale == written) released->m_transformLocal.scale = original;
			NiReleaseObject(released);
		}

		void Apply(NiNode* node, bool enabled)
		{
			if (pivot != node) Release();
			if (!enabled || !node || !node->m_parent) {
				Release();
				return;
			}
			float parent = node->m_parent->m_transformWorld.scale;
			float local = node->m_transformLocal.scale;
			float base = pivot && local == written ? original : local;
			if (!(parent > 0 && base > 0 && parent * base < 1)) {
				Release();
				return;
			}
			float fitted = 1.0f / parent;
			if (!std::isfinite(fitted)) {
				Release();
				return;
			}
			if (!pivot) NiReplaceObject(&pivot, node);
			original = base;
			written = fitted;
			node->m_transformLocal.scale = fitted;
		}
	};
}
