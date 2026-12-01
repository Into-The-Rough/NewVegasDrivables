#pragma once

#include <cmath>
#include <cstdint>

//decision core of the skateboard animation pack. the engine wrapper owns the
//clips and the idle channel, this owns which state the rider should be in
namespace DeckPolicy
{
	enum State : std::uint8_t
	{
		kSNone, kSStand, kSGesture, kSStartRide, kSRide, kSPush,
		kSTurnL, kSTurnR, kSCrouch, kSToCrouch, kSFromCrouch,
		kSDrag,
		kSStop,
		kSBalance,
		kSJumpStart,
		kSAir,
		kSLand,
		kSGrind
	};

	enum Group : std::uint8_t
	{
		kGStand, kGGesture, kGStartRide, kGRide, kGPushL, kGPushR,
		kGTurnL, kGTurnR, kGCrouchTurnL, kGCrouchTurnR, kGCrouch,
		kGToCrouch, kGFromCrouch, kGDrag, kGStopStand, kGStopCrouch,
		kGBalance, kGJumpStart, kGAirNormal, kGAirFlip, kGAirRoll,
		kGLandTouch,
		kGLandSoft,
		kGLandHard,
		kGGrind,
		kGGrindCrouch,
		kGGrindLeanL,
		kGGrindLeanR,
		kGGrindCrouchLeanL,
		kGGrindCrouchLeanR,
		kGroupCount
	};
	constexpr std::uint8_t kNoGroup = 0xFF;
	//seconds a rail pose holds before a lean or a crouch changes it
	constexpr float kRailSettle = 0.25f;
	constexpr float kQuarter = 1.5707963f;
	//a push is one stroke of the back leg, the push clip's length, and the rider rides out a rest before the next
	constexpr float kPushStroke = 2.6f;
	constexpr float kPushRest = 1.2f;

	//seconds a stroke lasts with its clip played at rate, a rate outside 0.25 to 2 plays it as made
	inline float PushStroke(float rate) { return rate >= 0.25f && rate <= 2.0f ? kPushStroke / rate : kPushStroke; }

	struct Signals
	{
		float speedMS = 0;
		bool kicking = false;
		float kickPhase = 0;
		float steer = 0;
		bool brake = false;
		bool crouch = false;
		bool airborne = false;
		bool flipping = false;
		float balanceStrain = 0;
		bool grinding = false;
		//a board lying across its rail: 1 its right side leads the slide, -1 its left, 0 a board along its rail
		std::int8_t railAcross = 0;
		//the push clip's playback rate
		float pushRate = 1.0f;
		//the rider rides the other way round on the board, the push clip would sweep its foot along the travel
		bool switched = false;
	};

	//clip counts per group, zero means the state cannot be entered
	struct Available
	{
		std::uint8_t count[kGroupCount] = {};
	};

	struct Machine
	{
		std::uint8_t state = kSNone;
		float stateTime = 0;
		float gestureTimer = 0;
		float variantTimer = 0;
		float pushRest = kPushRest;
		float steerSmooth = 0;
		bool crouched = false;
		bool airLatched = false;
		std::uint8_t airGroup = kGAirNormal;
		bool landPending = false;
		std::uint8_t landGroup = kGLandSoft;
		bool jumpStartPending = false;
		float freefallTime = 0;
		float airLostTime = 0;
		bool rollTurn = false;
		std::int8_t railAcross = 0;
	};

	struct Decision
	{
		bool request = false;
		std::uint8_t state = kSNone;
		std::uint8_t group = kGStand;
	};

	inline void Advance(Machine& m, float dt)
	{
		if (!std::isfinite(dt) || dt < 0) return;
		m.stateTime += dt;
	}

	inline Decision Request(Machine& m, std::uint8_t state, std::uint8_t group)
	{
		Decision d;
		d.request = true;
		d.state = state;
		d.group = group;
		if (state == kSPush) m.pushRest = 0;
		m.state = state;
		m.stateTime = 0;
		return d;
	}

	//a clamp that finished hands control back, per-state consequences land here
	inline void Finish(Machine& m)
	{
		switch (m.state) {
		case kSLand: m.landPending = false; break;
		case kSJumpStart: m.jumpStartPending = false; break;
		case kSToCrouch: m.crouched = true; break;
		case kSFromCrouch: m.crouched = false; break;
		default: break;
		}
		m.state = kSNone;
	}

	//units a group's clips stand their feet above the stand pose's, the rider sits that much lower while one plays.
	//a jump leaves from and lands in the ride stance and the air poses keep their own height over the board
	inline float FootLevel(std::uint8_t group)
	{
		switch (group) {
			case kGStand:
			case kGAirNormal:
			case kGAirFlip:
			case kGAirRoll: return 0;
			case kGGesture: return 2.5f;
			case kGCrouch:
			case kGCrouchTurnL:
			case kGCrouchTurnR: return 3.25f;
			case kGToCrouch:
			case kGFromCrouch: return 2.8f;
			case kGStopStand: return 1.2f;
			case kGStopCrouch: return 1.6f;
			case kGBalance:
			case kGGrind: return 2.0f;
			case kGGrindCrouch: return 3.9f;
			case kGGrindLeanL:
			case kGGrindLeanR: return 1.6f;
			case kGGrindCrouchLeanL:
			case kGGrindCrouchLeanR: return 4.05f;
			default: return 2.4f;
		}
	}

	//the share of the way back to the riding stance a group's clips have their upper body drawn. the pack throws the
	//torso, the head and the arms about more than the mod's other riders move. the stances are held as authored
	inline float Calm(std::uint8_t group)
	{
		switch (group) {
			case kGPushL:
			case kGPushR:
			case kGDrag: return 0.6f;
			case kGStopStand:
			case kGStopCrouch:
			case kGBalance:
			case kGJumpStart:
			case kGLandTouch:
			case kGLandSoft:
			case kGLandHard: return 0.5f;
			case kGAirNormal:
			case kGAirFlip:
			case kGAirRoll: return 0.4f;
			default: return 0;
		}
	}

	//seconds the rider's height takes over a change of clip
	constexpr float kFootSettle = 0.15f;

	//the calming following the clip on the channel, held while there is none
	inline float FollowCalm(float calm, std::uint8_t group, float dt)
	{
		if (group >= kGroupCount || !std::isfinite(dt) || !(dt > 0)) return calm;
		float target = Calm(group);
		float next = calm + (target - calm) * (1.0f - std::exp(-dt / kFootSettle));
		return std::fabs(target - next) < 0.001f ? target : next;
	}

	//the rider's drop following the clip on the channel, held while there is none
	inline float FollowFootLevel(float level, std::uint8_t group, float dt)
	{
		if (group >= kGroupCount || !std::isfinite(dt) || !(dt > 0)) return level;
		return level + (FootLevel(group) - level) * (1.0f - std::exp(-dt / kFootSettle));
	}

	//radians the rider is drawn turned from the board, anticlockwise from above. the pack's rail poses face the travel
	//with the board across it, the rider turns a quarter toward the side of the board that leads
	inline float Facing(std::uint8_t group, std::int8_t across)
	{
		if (group < kGGrind || group > kGGrindCrouchLeanR || !across) return 0;
		return across > 0 ? -kQuarter : kQuarter;
	}

	inline float FollowFacing(float facing, std::uint8_t group, std::int8_t across, float dt)
	{
		if (group >= kGroupCount || !std::isfinite(dt) || !(dt > 0)) return facing;
		float target = Facing(group, across);
		float next = facing + (target - facing) * (1.0f - std::exp(-dt / kFootSettle));
		return std::fabs(target - next) < 0.001f ? target : next;
	}

	//the pose a rail asks for. a board along its rail is ridden in the riding stance, balancing. one across its rail
	//takes the pack's rail poses, crouched while the jump winds up and leaning to a held steer key
	inline std::uint8_t RailGroup(const Signals& in, const Available& have)
	{
		if (!in.railAcross) {
			std::uint8_t along = in.crouch ? kGCrouch : kGBalance;
			return have.count[along] ? along : kGRide;
		}
		bool low = in.crouch && have.count[kGGrindCrouch];
		std::uint8_t leaning = in.steer <= -0.5f ? (low ? kGGrindCrouchLeanL : kGGrindLeanL)
			: in.steer >= 0.5f                   ? (low ? kGGrindCrouchLeanR : kGGrindLeanR)
												 : kNoGroup;
		if (leaning != kNoGroup && have.count[leaning]) return leaning;
		std::uint8_t stance = low ? kGGrindCrouch : kGGrind;
		return have.count[stance] ? stance : kGRide;
	}

	inline std::uint8_t GroupFor(const Machine& m, std::uint8_t state)
	{
		switch (state) {
		case kSStand: return kGStand;
		case kSGesture: return kGGesture;
		case kSStartRide: return kGStartRide;
		case kSPush: return kGPushR;
		case kSTurnL: return m.crouched ? kGCrouchTurnL : kGTurnL;
		case kSTurnR: return m.crouched ? kGCrouchTurnR : kGTurnR;
		case kSCrouch: return kGCrouch;
		case kSToCrouch: return kGToCrouch;
		case kSFromCrouch: return kGFromCrouch;
		case kSDrag: return kGDrag;
		case kSStop: return m.crouched ? kGStopCrouch : kGStopStand;
		case kSBalance: return kGBalance;
		default: return kGRide;
		}
	}

	//every other long flight takes a roll pose
	inline void NotifyJump(Machine& m, const Available& have, bool flip, float flightSeconds)
	{
		m.jumpStartPending = true;
		m.airLatched = true;
		m.airLostTime = 0;
		if (flip && have.count[kGAirFlip]) m.airGroup = kGAirFlip;
		else if (flightSeconds > 0.85f && have.count[kGAirRoll]) {
			m.rollTurn = !m.rollTurn;
			m.airGroup = m.rollTurn ? kGAirRoll : kGAirNormal;
		} else m.airGroup = kGAirNormal;
	}

	//false when no flight was in progress, the landing is then nothing to play
	inline bool NotifyLanding(Machine& m, const Available& have, float severity)
	{
		if (!m.airLatched && !m.jumpStartPending && m.state != kSAir) return false;
		m.airLatched = false;
		m.jumpStartPending = false;
		m.landPending = true;
		m.landGroup = severity > 0.5f ? kGLandHard
			: severity > 0.12f ? kGLandSoft : kGLandTouch;
		if (!have.count[m.landGroup]) m.landGroup = kGLandSoft;
		return true;
	}

	//one frame of decisions after the engine has maintained the current clip.
	//currentGroup is the group of the clip on the channel, kNoGroup when none
	inline Decision Step(Machine& m, const Signals& in, float dt, const Available& have,
		bool seenActive, std::uint8_t currentGroup)
	{
		Decision none;
		if (!std::isfinite(dt) || dt < 0) dt = 0;

		if (m.state != kSPush) m.pushRest += dt;

		//an unjumped drop still reads as flight after enough sustained air
		if (in.airborne && !m.airLatched && !m.landPending && !m.jumpStartPending) {
			m.freefallTime += dt;
			if (m.freefallTime > 0.30f) {
				m.airLatched = true;
				m.airGroup = kGAirNormal;
			}
		}
		else m.freefallTime = 0;
		//a landing event can be missed on shallow hops, ground contact clears the latch
		if (m.airLatched && !in.airborne) {
			m.airLostTime += dt;
			if (m.airLostTime > 0.25f) {
				m.airLatched = false;
				m.jumpStartPending = false;
				if (m.state == kSAir || m.state == kSJumpStart) m.state = kSNone;
			}
		}
		else m.airLostTime = 0;

		//the rail takes the rider at once from any clip and lets go at once, its landing is the grind itself
		if (in.grinding) {
			std::uint8_t pose = RailGroup(in, have);
			if (have.count[pose]) {
				m.airLatched = m.landPending = m.jumpStartPending = false;
				m.freefallTime = m.airLostTime = 0;
				m.railAcross = in.railAcross;
				if (m.state == kSGrind && (pose == currentGroup || m.stateTime < kRailSettle)) return none;
				return Request(m, kSGrind, pose);
			}
		}
		if (m.state == kSGrind) m.state = kSNone;

		//one-shots hold the floor until they finish
		if (m.state == kSLand || m.state == kSJumpStart || m.state == kSToCrouch
			|| m.state == kSFromCrouch || m.state == kSStop || m.state == kSStartRide) {
			//a jump start yields to the air pose once its pop has read
			if (m.state == kSJumpStart && seenActive && m.stateTime > 0.30f)
				Finish(m);
			else if (m.state == kSStartRide && in.speedMS < 0.3f && m.stateTime > 0.4f)
				Finish(m);
			//a stop is the board coming to rest, one that rolls on has nothing to settle
			else if (m.state == kSStop && in.speedMS > 1.0f)
				Finish(m);
			//a pop or a drop takes the floor from a transition made on the ground
			else if (m.state != kSLand && m.state != kSJumpStart
				&& (m.landPending || m.jumpStartPending || m.airLatched))
				Finish(m);
			else return none;
		}

		std::uint8_t want = m.state;
		std::uint8_t group = 0;
		if (m.landPending) {
			want = kSLand;
			group = m.landGroup;
		}
		else if (m.jumpStartPending && have.count[kGJumpStart]) {
			want = kSJumpStart;
			group = kGJumpStart;
		}
		else if (m.airLatched) {
			want = kSAir;
			group = m.airGroup;
		}
		else {
			bool moving = in.speedMS > 0.6f;
			//smoothed steer with hysteresis, digital key taps never flick the state
			float k = dt * 6.0f;
			if (k > 1.0f) k = 1.0f;
			m.steerSmooth += (in.steer - m.steerSmooth) * k;
			bool inTurn = m.state == kSTurnL || m.state == kSTurnR;
			bool turning = std::fabs(m.steerSmooth) > (inTurn ? 0.30f : 0.55f)
				&& in.speedMS > 1.5f;
			if (!moving) {
				bool wasRiding = m.state == kSRide || m.state == kSPush || m.state == kSDrag
					|| m.state == kSTurnL || m.state == kSTurnR || m.state == kSBalance;
				if (wasRiding && have.count[m.crouched ? kGStopCrouch : kGStopStand])
					want = kSStop;
				else if (m.crouched && in.crouch) want = kSCrouch;
				else {
					if (m.crouched) m.crouched = false;
					m.gestureTimer += dt;
					if (m.state == kSGesture) {
						if (m.gestureTimer > 5.0f) { want = kSStand; m.gestureTimer = 0; }
					}
					else if (m.gestureTimer > 12.0f && have.count[kGGesture]) {
						want = kSGesture;
						m.gestureTimer = 0;
					}
					else want = kSStand;
				}
			}
			else {
				m.gestureTimer = 0;
				if (m.state == kSStand || m.state == kSGesture || m.state == kSNone) {
					if ((m.state == kSStand || m.state == kSGesture) && have.count[kGStartRide])
						return Request(m, kSStartRide, kGStartRide);
				}
				bool stroking = m.state == kSPush && m.stateTime < PushStroke(in.pushRate);
				if (in.crouch != m.crouched && !in.kicking && !stroking) {
					std::uint8_t transition = in.crouch ? kGToCrouch : kGFromCrouch;
					if (have.count[transition])
						return Request(m, in.crouch ? kSToCrouch : kSFromCrouch, transition);
					m.crouched = in.crouch;
				}
				if (in.brake && in.speedMS > 1.0f && have.count[kGDrag]) want = kSDrag;
				else if (!m.crouched && have.count[kGPushR]
					&& (stroking || (in.kicking && !in.switched && m.pushRest >= kPushRest))) want = kSPush;
				else if (in.balanceStrain > 0.35f && !m.crouched && have.count[kGBalance])
					want = kSBalance;
				else if (turning && have.count[GroupFor(m, in.steer < 0 ? kSTurnL : kSTurnR)])
					want = in.steer < 0 ? kSTurnL : kSTurnR;
				else want = m.crouched ? kSCrouch : kSRide;
			}
			group = GroupFor(m, want);
		}

		if (want != m.state) {
			//a state with no clip is never entered, the engine had nothing to play
			if (!have.count[group]) return none;
			//loop states settle briefly before yielding so blends read cleanly
			bool eventState = want == kSLand || want == kSJumpStart || want == kSAir
				|| want == kSStop;
			if (eventState || m.stateTime > 0.6f || m.state == kSNone)
				return Request(m, want, group);
			return none;
		}

		//long-lived loops rotate their variants for life
		if ((m.state == kSRide || m.state == kSCrouch) && seenActive) {
			m.variantTimer += dt;
			if (m.variantTimer > 9.0f && have.count[group] > 1) {
				m.variantTimer = 0;
				return Request(m, m.state, group);
			}
		}
		else m.variantTimer = 0;

		return none;
	}
}
