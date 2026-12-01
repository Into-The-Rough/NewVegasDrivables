#pragma once

#include "DynamicsCore.h"
#include "FlatTyre.h"
#include "HavokBody.h"

namespace DrivingDynamics
{
	struct PatchContactSetup
	{
		bool bicycle = false;
		bool motorcycle = false;
		bool tandemRear = false;
		bool airborne = false;
		bool rollover = false;
		bool physicalRollover = false;
		bool measuredSuspensionLoad = false;
		//applied wheel loads are the tyre loads, with no weight model behind them
		bool measuredLoadAuthority = false;
		float upDot = 1;
		float restLenF = 0;
		float restLenR = 0;
		std::uint32_t tyrePopped = 0;
		float flatGrip = FlatTyre::kPoppedGrip;
	};

	//borrowed previous-frame samples; consumed synchronously, never retained
	struct PatchContactSamples
	{
		const bool (&hit)[kPatchCount];
		const bool (&grounded)[kPatchCount];
		const float (&support)[kPatchCount];
		const float (&havokLoad)[kPatchCount];
		const float (&legacyLoad)[kPatchCount];
		const float (&friction)[kPatchCount];
		const float (&springLength)[kPatchCount];
		const float (&previousLength)[kPatchCount];
	};

	//converts plugin tyre/suspension policy to solver inputs; no engine sampling
	inline void PreparePatchContacts(FrameInput& input, const PatchContactSetup& setup,
		const PatchContactSamples& samples)
	{
		bool rolloverActive = setup.rollover || setup.physicalRollover;
		for (int w = 0; w < kPatchCount; w++) {
			bool activePatch = !setup.bicycle || w == 0 || w == 2;
			input.hit[w] = activePatch && samples.hit[w];
			bool recoveredTyre = setup.motorcycle && setup.measuredSuspensionLoad
				&& HavokBody::MotorcycleTyreContactDuringRollover(
					setup.physicalRollover, setup.rollover, setup.airborne, setup.upDot,
					input.hit[w], samples.support[w], samples.havokLoad[w]);
			input.supported[w] = activePatch && samples.grounded[w]
				&& !setup.airborne && (!rolloverActive || recoveredTyre);
			input.support[w] = input.supported[w] ? samples.support[w] : 0;
			//real newtons under havok, legacy forces retain their original units
			input.suspensionLoad[w] = setup.measuredSuspensionLoad ? samples.havokLoad[w] : samples.legacyLoad[w];
			input.surfaceFriction[w] = samples.friction[w];
			input.surfaceFriction[w] *= FlatTyre::PatchGrip(setup.tyrePopped, w, setup.tandemRear, setup.flatGrip);
			input.freeRolling[w] = true;
			//previous-frame probe deflection in metres, same lag as suspensionLoad
			float restLen = w < 2 ? setup.restLenF : setup.restLenR;
			input.springDeflection[w] = (restLen - samples.springLength[w]) / 70.0f;
			float springStep = samples.previousLength[w] - samples.springLength[w];
			if (springStep > 4.0f) springStep = 4.0f;
			else if (springStep < -4.0f) springStep = -4.0f;
			input.springDeflectionRate[w] = input.dt > 0.001f ? springStep / input.dt / 70.0f : 0;
		}
		input.suspensionLoadMeasured = setup.measuredSuspensionLoad;
		input.suspensionLoadAuthority = setup.measuredSuspensionLoad && setup.measuredLoadAuthority;
	}
}
