#pragma once

#include "src/BuildMode.h"
#include "dynamics/TrackedRollDiagnostic.h"

class hkpRigidBody;
struct hkCdBody;

namespace HavokContact {
	struct Point;
}

namespace Drivables::TrackedRollTrace {
	using Stage = TrackedRollDiagnostic::Stage;

#if DRIVABLES_BUILD_MODE == 0
	void CaptureContact(const hkpRigidBody* ours, const hkpRigidBody* other,
		const hkCdBody* oursCd, const hkCdBody* otherCd,
		const HavokContact::Point* point, bool oursIsA, bool toi, bool rejected);
	void BeforeStage(Stage stage);
	void AfterStage(Stage stage);
	void AfterHullLimit();
	void Reset();

	struct Frame {
		unsigned expectedFrame = 0;
		bool active = false;
		Frame();
		~Frame();
	};

	struct StageScope {
		Stage stage;

		explicit StageScope(Stage s) : stage(s) { BeforeStage(s); }

		~StageScope() { AfterStage(stage); }
	};
#else
	inline void CaptureContact(const hkpRigidBody*, const hkpRigidBody*,
		const hkCdBody*, const hkCdBody*, const HavokContact::Point*,
		bool, bool, bool) {}

	inline void BeforeStage(Stage) {}

	inline void AfterStage(Stage) {}

	inline void AfterHullLimit() {}

	inline void Reset() {}

	struct Frame {};

	struct StageScope {
		explicit StageScope(Stage) {}
	};
#endif
}
