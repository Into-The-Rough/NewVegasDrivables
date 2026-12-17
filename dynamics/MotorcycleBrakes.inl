inline void BalanceMotorcycleBrakes(State& state, const Parameters& p, const FrameInput& input)
{
	if (!p.motorcycle || !p.bicycle || input.motorcycleHandlingPreset != kHandlingBalanced
		|| state.forward <= 2 || input.handbrake > 0 || state.parkingBrake || state.donut.blend > 0) return;
	float request = state.brakeTorque[0] + state.brakeTorque[2];
	if (!(request > 0)) return;
	float front = PatchLongLimit(state.patch[0], p.lateralGripScale) * p.wheelRadiusF;
	float rear = PatchLongLimit(state.patch[2], p.lateralGripScale) * p.wheelRadiusR;
	float available = front + rear;
	//the rear brake also has to oppose the clutch as the bike slows
	float drive = rear > 0 ? Clamp(state.driveTorque[2], 0, state.brakeTorque[2]) : 0;
	float fraction = available > 0 ? Clamp((request - drive) / available, 0, 0.94f) : 0;
	float blend = Smooth(Clamp((state.forward - 2) / 3, 0, 1));
	for (int w = 0; w <= 2; w += 2) {
		float slip = -state.patch[w].slipRatio;
		float release = Smooth(Clamp((slip - 0.09f) / 0.08f, 0, 1));
		float torque = (w == 0 ? front * fraction : rear * fraction + drive) * (1 - release);
		state.brakeTorque[w] += blend * (torque - state.brakeTorque[w]);
	}
}
