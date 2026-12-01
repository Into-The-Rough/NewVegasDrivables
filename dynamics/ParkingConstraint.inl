inline void AddParkingForce(State& state, ContactPatch& patch, float force)
{
	if (force == 0) return;
	patch.forceLong += force;
	patch.relaxedLong = patch.forceLong / patch.capacity;
	patch.utilization = std::sqrt(patch.relaxedLong * patch.relaxedLong
		+ patch.relaxedLat * patch.relaxedLat);
	state.sumForward += force;
	state.yawMoment -= patch.y * force;
	state.power += force * patch.velocityLong;
	state.parkingForce += force;
}

inline void ApplyParkingLongitudinal(State& state, const Parameters& p, float step)
{
	state.parkingForce = 0;
	if (!state.parkingBrake || step <= 0) return;
	float required = -state.sumForward - state.forward * p.mass / step;
	bool positive = required > 0;
	float leftRoom = PatchLongRoom(state.patch[2], p.lateralGripScale, positive);
	if (p.bicycle) {
		float applied = Clamp(required, -leftRoom, leftRoom);
		AddParkingForce(state, state.patch[2], applied);
		return;
	}
	float rightRoom = PatchLongRoom(state.patch[3], p.lateralGripScale, positive);
	float available = leftRoom + rightRoom;
	if (available <= 0) return;
	float applied = Clamp(required, -available, available);
	float magnitude = std::fabs(applied);
	float left = magnitude * 0.5f;
	if (left > leftRoom) left = leftRoom;
	float right = magnitude - left;
	if (right > rightRoom) right = rightRoom;
	float remaining = magnitude - left - right;
	if (remaining > 0 && left < leftRoom) {
		float more = leftRoom - left;
		if (more > remaining) more = remaining;
		left += more;
		remaining -= more;
	}
	if (remaining > 0 && right < rightRoom) {
		float more = rightRoom - right;
		if (more > remaining) more = remaining;
		right += more;
	}
	if (!positive) {
		left = -left;
		right = -right;
	}
	AddParkingForce(state, state.patch[2], left);
	AddParkingForce(state, state.patch[3], right);
}

inline bool ParkingAtRest(const State& state)
{
	return state.parkingBrake && std::fabs(state.forward) < 0.75f
		&& std::fabs(state.left) < 0.50f && std::fabs(state.yawRate) < 0.25f;
}

inline void PredictParkingGravity(State& state, const Parameters& p, const FrameInput& input, float step)
{
	if (!input.integrate || !ParkingAtRest(state) || state.sumLoad <= 0
		|| !Finite(input.externalAccelerationLong) || !Finite(input.externalAccelerationLat)) return;
	float cs = std::cos(state.headingDelta), sn = std::sin(state.headingDelta);
	state.sumForward += p.mass * (cs * input.externalAccelerationLong + sn * input.externalAccelerationLat);
	state.sumLeft += p.mass * (-sn * input.externalAccelerationLong + cs * input.externalAccelerationLat);
	state.externalForward += input.externalAccelerationLong * step;
	state.externalLeft += input.externalAccelerationLat * step;
}

inline float ParkingLateralScale(const ContactPatch& patch, float lateralGripScale, float force)
{
	if (force == 0) return 1;
	if (!patch.supported || patch.capacity <= 0) return 0;
	float lateralCapacity = patch.capacity * Clamp(lateralGripScale, 0.5f, 1.5f);
	float x = patch.forceLong / patch.capacity, y = patch.forceLat / lateralCapacity;
	float dx = force * std::sin(patch.steer) / patch.capacity;
	float dy = force * std::cos(patch.steer) / lateralCapacity;
	float a = dx * dx + dy * dy;
	if (a <= 0) return 1;
	float b = x * dx + y * dy;
	float c = x * x + y * y - 1;
	float discriminant = b * b - a * c;
	if (discriminant < 0) return 0;
	return Clamp((-b + std::sqrt(discriminant)) / a, 0, 1);
}

inline void ApplyParkingConstraint(State& state, const Parameters& p, float step)
{
	state.parkingLateralForce = 0;
	ApplyParkingLongitudinal(state, p, step);
	if (step <= 0 || !ParkingAtRest(state)) return;
	float capacity[2] = {};
	for (int w = 0; w < kPatchCount; w++)
		if (PatchActive(p, w) && state.patch[w].supported)
			capacity[w / 2] += state.patch[w].capacity;
	float wheelbase = p.frontDistance + p.rearDistance;
	if (capacity[0] <= 0 || capacity[1] <= 0 || wheelbase <= 0) return;
	float required = -state.sumLeft - state.left * p.mass / step;
	float yaw = -state.yawMoment - state.yawRate * YawInertia(p) / step;
	float axle[2] = {(yaw + p.rearDistance * required) / wheelbase,
		(p.frontDistance * required - yaw) / wheelbase};
	float force[kPatchCount] = {}, scale = 1;
	for (int w = 0; w < kPatchCount; w++) {
		const ContactPatch& patch = state.patch[w];
		if (!PatchActive(p, w) || !patch.supported) continue;
		force[w] = axle[w / 2] * patch.capacity / capacity[w / 2];
		float room = ParkingLateralScale(patch, p.lateralGripScale, force[w]);
		if (room < scale) scale = room;
	}
	for (int w = 0; w < kPatchCount; w++) {
		float applied = force[w] * scale;
		if (applied == 0) continue;
		ContactPatch& patch = state.patch[w];
		float longitudinal = applied * std::sin(patch.steer);
		float lateral = applied * std::cos(patch.steer);
		patch.forceLong += longitudinal;
		patch.forceLat += lateral;
		patch.relaxedLong = patch.forceLong / patch.capacity;
		patch.relaxedLat = patch.forceLat / (patch.capacity * Clamp(p.lateralGripScale, 0.5f, 1.5f));
		patch.utilization = std::sqrt(patch.relaxedLong * patch.relaxedLong + patch.relaxedLat * patch.relaxedLat);
		state.sumLeft += applied;
		state.yawMoment += patch.x * applied;
		state.power += longitudinal * patch.velocityLong + lateral * patch.velocityLat;
		state.parkingLateralForce += applied;
	}
}
