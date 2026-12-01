namespace AllWheelDrive
{
	struct Coupling
	{
		float share[kPatchCount] = { .25f, .25f, .25f, .25f };
		float freeOmega = 0;
		float omega = 0;
		float inverseInertia = 0;
		float torqueLimit = 0;
	};

	inline bool Enabled(const Parameters& p)
	{
		return p.allWheelDrive && !p.bicycle && !p.motorcycle;
	}

	inline Coupling Prepare(const State& state, const Parameters& p, float step)
	{
		Coupling result;
		if (p.tractionControl) {
			for (int w = 0; w < kPatchCount; ++w) {
				const ContactPatch& patch = state.patch[w];
				float budget = 0;
				if (patch.supported && patch.normalLoad > 0) {
					float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
					if (radius < .05f) radius = .05f;
					float inertia = w < 2 ? p.wheelInertiaF : p.wheelInertiaR;
					if (inertia < .05f) inertia = .05f;
					float direction = state.direction < 0 ? -1.f : 1.f;
					float slipSpeed = 1.5f + .20f * std::fabs(patch.velocityLong);
					float targetOmega = (direction * patch.velocityLong + slipSpeed) / radius;
					float resistance = direction * (patch.forceLong * radius
						+ patch.wheelOmega * p.wheelDamping);
					//solve the implicit wheel step for the largest torque below the slip target
					budget = resistance + (targetOmega - direction * patch.wheelOmega)
						* (inertia / step + patch.longitudinalGain * radius * radius);
					if (budget < 0) budget = 0;
				}
				float climbRadius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
				if (climbRadius < .05f) climbRadius = .05f;
				budget += state.climbCapacity[w] * climbRadius;
				result.share[w] = budget;
				result.torqueLimit += budget;
			}
			for (int w = 0; w < kPatchCount; ++w)
				result.share[w] = result.torqueLimit > .001f
					? result.share[w] / result.torqueLimit : .25f;
		}
		for (int w = 0; w < kPatchCount; ++w) {
			const ContactPatch& patch = state.patch[w];
			float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
			if (radius < .05f) radius = .05f;
			float inertia = w < 2 ? p.wheelInertiaF : p.wheelInertiaR;
			if (inertia < .05f) inertia = .05f;
			inertia += patch.longitudinalGain * radius * radius * step;
			float external = -patch.forceLong * radius - patch.wheelOmega * p.wheelDamping;
			result.freeOmega += result.share[w] * (patch.wheelOmega + external * step / inertia);
			result.omega += result.share[w] * patch.wheelOmega;
			result.inverseInertia += result.share[w] * result.share[w] / inertia;
		}
		return result;
	}

	inline float LimitCombustion(const State& state, const Parameters& p,
		const Coupling& coupling, float ratio, float friction, float combustion)
	{
		float torqueRatio = std::fabs(ratio * p.drivelineEfficiency);
		if (!p.tractionControl || torqueRatio < .001f || combustion <= 0) return combustion;
		float targetOmega = coupling.omega * ratio;
		//the automatic launch clutch finishes engaging 2200 rpm above idle
		float launchOmega = RPMToOmega(p.engineIdleRPM + 2200.f);
		if (targetOmega < launchOmega) targetOmega = launchOmega;
		float allowed = coupling.torqueLimit / torqueRatio + friction
			+ p.engineInertia * (targetOmega - state.engineOmega) * 12.f;
		return Clamp(allowed, 0, combustion);
	}

	inline float CoupledOmega(const State& state)
	{
		float omega = 0;
		for (int w = 0; w < kPatchCount; ++w)
			omega += state.patch[w].wheelOmega * (std::fabs(state.axleTorque) > .001f
				? state.driveTorque[w] / state.axleTorque : .25f);
		return omega;
	}
}
