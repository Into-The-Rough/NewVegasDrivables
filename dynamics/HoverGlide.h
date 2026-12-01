#pragma once

#include <cmath>

namespace HoverGlide {
	constexpr float kPassiveRise = 24.0f;
	constexpr float kMaximumRise = 320.0f;
	constexpr float kMaximumLift = 304.0f;
	constexpr float kMaximumRiseRate = 720.0f;
	constexpr float kColumnDistanceBand = 96.0f;
	constexpr float kCorridorForwardSlack = 24.0f;
	constexpr float kMinimumMeasuredRise = 20.0f;

	enum Decision : unsigned char {
		kClear,
		kPassive,
		kGlide,
		kBlock
	};

	enum Reason : unsigned char {
		kReasonNone,
		kReasonActor,
		kReasonMissingTop,
		kReasonBelowRoad,
		kReasonTooHigh,
		kReasonCeiling,
		kReasonInvalid
	};

	enum Phase : unsigned char {
		kPhaseClear,
		kPhaseRising,
		kPhaseCrossing,
		kPhaseRelease,
		kPhaseSettling
	};

	struct Observation {
		bool valid = true;
		bool toeHit = false;
		bool actor = false;
		bool topHit = false;
		bool ceilingBlocked = false;
		float roadZ = 0;
		float topZ = 0;
		float normalZ = 0;
		float currentHover = 0;
	};

	struct HeightEnvelope {
		bool complete = true;
		unsigned samples = 0;
		float maximumRise = -4096.0f;
		float peakRoadZ = 0;
		float peakTopZ = 0;
		float peakNormalZ = 0;
	};

	struct Classification {
		Decision decision = kClear;
		Reason reason = kReasonNone;
		float rise = 0;
		float extraLift = 0;
		float distance = 4096.0f;
	};

	struct Column {
		Decision decision = kClear;
		Reason reason = kReasonNone;
		float extraLift = 0;
		float age = 1000.0f;
		unsigned sourceRefID = 0;
		float remainingDistance = 4096.0f;
	};

	struct State {
		Column column[3];
		int scanColumn = 0;
		float direction = 1.0f;
		float lift = 0;
		float liftVelocity = 0;
		float targetLift = 0;
		float clearTime = 0;
		float travel = 0;
		float holdUntilTravel = 0;
		float riseRate = 180.0f;
		Phase phase = kPhaseClear;
		unsigned lastLoggedRefID = 0;
		Decision lastLoggedDecision = kClear;
		Reason lastLoggedReason = kReasonNone;
		float logCooldown = 0;
		bool loggedCandidate = false;
		bool controllerBypass = false;
		bool controllerCompletionPending = false;
		bool controllerHardBlocked = false;
		bool flightLogged = false;
		bool mountedAuthorityLogged = false;
		bool wallCorridorLogged = false;
		bool wallTraversalLogged = false;
	};

	inline bool Finite(float value)
	{
		return std::isfinite(value);
	}

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	inline float PredictRoadZ(float centreZ, float pitch, float roll,
		float forward, float left)
	{
		if (!Finite(centreZ) || !Finite(pitch) || !Finite(roll)
			|| !Finite(forward) || !Finite(left))
			return centreZ;
		return centreZ + std::tan(pitch) * forward + std::tan(roll) * left;
	}

	inline bool AddedHeightClearanceBand(float vehicleTop, float obstacleTop,
		float extraLift, float& fromZ, float& toZ)
	{
		if (!Finite(vehicleTop) || !Finite(obstacleTop) || !Finite(extraLift)
			|| extraLift <= 0)
			return false;
		fromZ = (vehicleTop > obstacleTop ? vehicleTop : obstacleTop) + 1.0f;
		toZ = vehicleTop + extraLift + 4.0f;
		return Finite(fromZ) && Finite(toZ) && toZ > fromZ;
	}

	inline void AddHeightSample(HeightEnvelope& envelope, bool hit,
		float roadZ, float topZ, float normalZ)
	{
		if (!hit || !Finite(roadZ) || !Finite(topZ)) {
			envelope.complete = false;
			return;
		}
		envelope.samples++;
		float rise = topZ - roadZ;
		if (rise > envelope.maximumRise) {
			envelope.maximumRise = rise;
			envelope.peakRoadZ = roadZ;
			envelope.peakTopZ = topZ;
			envelope.peakNormalZ = normalZ;
		}
	}

	inline bool HeightEnvelopeReady(const HeightEnvelope& envelope,
		unsigned expectedSamples)
	{
		return expectedSamples > 0 && envelope.complete
			&& envelope.samples == expectedSamples
			&& Finite(envelope.maximumRise)
			&& Finite(envelope.peakRoadZ) && Finite(envelope.peakTopZ);
	}

	inline Classification Classify(const Observation& observation)
	{
		Classification result;
		if (!observation.toeHit) return result;
		result.decision = kBlock;
		if (!observation.valid) {
			result.reason = kReasonInvalid;
			return result;
		}
		if (observation.actor) {
			result.reason = kReasonActor;
			return result;
		}
		if (!observation.topHit) {
			result.reason = kReasonMissingTop;
			return result;
		}
		if (!Finite(observation.roadZ) || !Finite(observation.topZ)
			|| !Finite(observation.currentHover)) {
			result.reason = kReasonInvalid;
			return result;
		}
		result.rise = observation.topZ - observation.roadZ;
		if (result.rise < -8.0f) {
			result.reason = kReasonBelowRoad;
			return result;
		}
		if (result.rise < kMinimumMeasuredRise) {
			result.reason = kReasonMissingTop;
			return result;
		}
		if (result.rise <= kPassiveRise) {
			result.decision = kPassive;
			result.reason = kReasonNone;
			return result;
		}
		if (result.rise > kMaximumRise) {
			result.reason = kReasonTooHigh;
			return result;
		}
		if (observation.ceilingBlocked) {
			result.reason = kReasonCeiling;
			return result;
		}
		result.decision = kGlide;
		result.reason = kReasonNone;
		result.extraLift = Clamp(result.rise + 8.0f - observation.currentHover,
			0.0f, kMaximumLift);
		return result;
	}

	inline void ClearColumns(State& state)
	{
		for (int i = 0; i < 3; i++) state.column[i] = Column();
	}

	inline bool SetDirection(State& state, float direction)
	{
		float resolved = direction < 0 ? -1.0f : 1.0f;
		if (resolved == state.direction) return false;
		state.direction = resolved;
		state.scanColumn = 0;
		ClearColumns(state);
		return true;
	}

	inline int NextColumn(State& state)
	{
		int column = state.scanColumn;
		state.scanColumn = (state.scanColumn + 1) % 3;
		return column;
	}

	inline void Age(State& state, float dt)
	{
		if (!Finite(dt) || dt <= 0) return;
		for (int i = 0; i < 3; i++) {
			state.column[i].age += dt;
			if (state.column[i].age > 1000.0f) state.column[i].age = 1000.0f;
		}
		state.logCooldown -= dt;
		if (state.logCooldown < 0) state.logCooldown = 0;
	}

	inline void AdvanceDistance(State& state, float distance)
	{
		if (!Finite(distance) || distance < 0) return;
		for (int i = 0; i < 3; i++) {
			if (state.column[i].decision == kClear) continue;
			state.column[i].remainingDistance -= distance;
		}
	}

	inline void Store(State& state, int column, const Classification& result,
		unsigned sourceRefID = 0, float distance = 0)
	{
		if (column < 0 || column >= 3) return;
		state.column[column].decision = result.decision;
		state.column[column].reason = result.reason;
		state.column[column].extraLift = result.extraLift;
		state.column[column].age = 0;
		state.column[column].sourceRefID = sourceRefID;
		state.column[column].remainingDistance = Finite(distance)
			? distance
			: 0;
	}

	inline bool MatchesGlideRef(const State& state, unsigned refID,
		float distance, float maximumAge = 0.12f,
		float distanceBand = kColumnDistanceBand)
	{
		if (!refID) return false;
		for (int i = 0; i < 3; i++) {
			const Column& column = state.column[i];
			if (column.age <= maximumAge && column.decision == kGlide
				&& column.sourceRefID == refID
				&& Finite(column.remainingDistance)
				&& std::fabs(column.remainingDistance - distance) <= distanceBand)
				return true;
		}
		return false;
	}

	inline Classification Aggregate(const State& state, float maximumAge = 0.12f,
		float distanceBand = kColumnDistanceBand)
	{
		Classification result;
		float nearest = 4096.0f;
		for (int i = 0; i < 3; i++) {
			const Column& column = state.column[i];
			if (column.age > maximumAge || column.decision == kClear
				|| !Finite(column.remainingDistance)
				|| column.remainingDistance < -32.0f)
				continue;
			if (column.remainingDistance < nearest)
				nearest = column.remainingDistance;
		}
		if (nearest == 4096.0f) return result;
		result.distance = nearest;
		bool passive = false;
		for (int i = 0; i < 3; i++) {
			const Column& column = state.column[i];
			if (column.age > maximumAge || column.decision == kClear
				|| !Finite(column.remainingDistance)
				|| column.remainingDistance < -32.0f
				|| column.remainingDistance > nearest + distanceBand)
				continue;
			if (column.decision == kBlock) {
				result.decision = kBlock;
				result.reason = column.reason;
				result.extraLift = 0;
				return result;
			}
			if (column.decision == kGlide) {
				result.decision = kGlide;
				if (column.extraLift > result.extraLift)
					result.extraLift = column.extraLift;
			} else if (column.decision == kPassive) passive = true;
		}
		if (result.decision != kGlide && passive) result.decision = kPassive;
		return result;
	}

	inline bool MatchesGlideCorridor(const Classification& sweep, float distance,
		float distanceBand = kColumnDistanceBand,
		float forwardSlack = kCorridorForwardSlack)
	{
		if (sweep.decision != kGlide || !Finite(sweep.distance)
			|| !Finite(distance) || distance < 0)
			return false;
		float delta = distance - sweep.distance;
		return delta >= -distanceBand && delta <= forwardSlack;
	}

	inline bool OwnsWallTraversal(const State& state, bool currentHard,
		float hitDistance, float wallReach)
	{
		return !currentHard && Finite(hitDistance) && Finite(wallReach)
			&& hitDistance >= 0 && hitDistance < wallReach
			&& state.controllerBypass && !state.controllerHardBlocked
			&& Finite(state.travel) && Finite(state.holdUntilTravel)
			&& state.targetLift > 0 && state.travel < state.holdUntilTravel;
	}

	inline bool FlightWindowActive(const State& state)
	{
		return state.phase != kPhaseClear || state.lift > 0
			|| state.targetLift > 0 || state.controllerBypass
			|| state.controllerCompletionPending;
	}

	inline bool AbsorbsLanding(bool hoverVehicle, const State& state)
	{
		return hoverVehicle && FlightWindowActive(state);
	}

	inline float CameraLift(bool hoverVehicle, const State& state)
	{
		return hoverVehicle && Finite(state.lift) && state.lift > 0
			? state.lift
			: 0;
	}

	inline bool RetainsCommittedTraversal(const State& state,
		const Classification& observation)
	{
		bool inconclusive = observation.decision == kBlock
			&& (observation.reason == kReasonMissingTop
				|| observation.reason == kReasonBelowRoad);
		return inconclusive && state.controllerBypass
			&& !state.controllerHardBlocked && state.targetLift > 0
			&& Finite(state.travel) && Finite(state.holdUntilTravel)
			&& state.travel < state.holdUntilTravel;
	}

	inline float RequiredRiseRate(float extraLift, float speed,
		float distance)
	{
		if (!Finite(extraLift) || !Finite(speed) || !Finite(distance)
			|| extraLift <= 0 || speed < 0)
			return 180.0f;
		float usable = distance - 48.0f;
		if (usable < 70.0f) usable = 70.0f;
		return Clamp(extraLift * speed / usable * 1.2f,
			180.0f, kMaximumRiseRate);
	}

	inline bool UsesMountedAuthority(bool activeMove, bool hoverVehicle)
	{
		return activeMove && hoverVehicle;
	}

	inline void FinishControllerTraversal(State& state)
	{
		state.controllerCompletionPending = false;
	}

	inline void Abort(State& state)
	{
		ClearColumns(state);
		state.lift = 0;
		state.liftVelocity = 0;
		state.targetLift = 0;
		state.clearTime = 0;
		state.travel = 0;
		state.holdUntilTravel = 0;
		state.riseRate = 180.0f;
		state.controllerBypass = false;
		state.controllerCompletionPending = false;
		state.controllerHardBlocked = false;
		state.wallCorridorLogged = false;
		state.wallTraversalLogged = false;
		state.phase = kPhaseClear;
	}

	inline void AdvanceVirtualLift(State& state, const Classification& sweep,
		bool underVehicle, bool enabled, float horizontalSpeed, float dt,
		float riseRate = 180.0f, float settleRate = 90.0f)
	{
		if (!enabled || !Finite(horizontalSpeed) || !Finite(dt)
			|| !Finite(riseRate) || !Finite(settleRate) || dt <= 0) {
			Abort(state);
			return;
		}
		dt = Clamp(dt, 0, 0.05f);
		if (state.lift > 0 || sweep.decision == kGlide)
			state.travel += std::fabs(horizontalSpeed) * 70.0f * dt;
		bool wasControllerBypass = state.controllerBypass;
		if (sweep.decision == kBlock) {
			state.targetLift = 0;
			state.clearTime = 0;
			state.phase = state.lift > 0 ? kPhaseSettling : kPhaseClear;
		} else if (sweep.decision == kGlide) {
			if (state.lift <= 0) state.travel = 0;
			if (sweep.extraLift > state.targetLift) state.targetLift = sweep.extraLift;
			state.clearTime = 0;
			state.phase = state.lift + 0.05f < state.targetLift
				? kPhaseRising
				: kPhaseCrossing;
		} else if (underVehicle && state.targetLift > 0) {
			state.clearTime = 0;
			state.phase = kPhaseCrossing;
		} else if (state.targetLift > 0) {
			state.clearTime += dt;
			state.phase = kPhaseRelease;
			if (state.clearTime >= 0.12f) state.targetLift = 0;
		}
		float previous = state.lift;
		float rate = state.targetLift > state.lift
			? Clamp(riseRate, 180.0f, kMaximumRiseRate)
			: Clamp(settleRate, 30.0f, 180.0f);
		float step = rate * dt;
		if (state.lift < state.targetLift)
			state.lift = state.lift + step < state.targetLift
				? state.lift + step
				: state.targetLift;
		else if (state.lift > state.targetLift)
			state.lift = state.lift - step > state.targetLift
				? state.lift - step
				: state.targetLift;
		state.liftVelocity = (state.lift - previous) / dt;
		if (state.targetLift <= 0 && state.lift > 0) state.phase = kPhaseSettling;
		if (state.targetLift <= 0 && state.lift <= 0) {
			state.lift = 0;
			state.liftVelocity = 0;
			state.clearTime = 0;
			state.holdUntilTravel = 0;
			state.riseRate = 180.0f;
			state.phase = kPhaseClear;
		}
		if (sweep.decision == kBlock)
			state.controllerHardBlocked = true;
		else if (state.targetLift <= 0 && state.lift <= 0)
			state.controllerHardBlocked = false;
		state.controllerBypass = !state.controllerHardBlocked
			&& (state.targetLift > 0 || state.lift > 0);
		if (state.controllerHardBlocked) {
			state.controllerCompletionPending = false;
		} else if (state.controllerBypass) {
			state.controllerCompletionPending = true;
			if (!wasControllerBypass) {
				state.wallCorridorLogged = false;
				state.wallTraversalLogged = false;
			}
		}
	}

	inline const char* DecisionName(Decision decision)
	{
		switch (decision) {
			case kPassive: return "passive";
			case kGlide: return "glide";
			case kBlock: return "block";
			default: return "clear";
		}
	}

	inline const char* ReasonName(Reason reason)
	{
		switch (reason) {
			case kReasonActor: return "actor";
			case kReasonMissingTop: return "missing-top";
			case kReasonBelowRoad: return "below-road";
			case kReasonTooHigh: return "too-high";
			case kReasonCeiling: return "ceiling";
			case kReasonInvalid: return "invalid";
			default: return "none";
		}
	}
}
