#include "FlightAudio.h"
#include "SessionAudio.h"
#include "BankLoopRuntime.h"
#include "LoopApi.h"
#include "CueApi.h"
#include "drivables/OneBody.h"
#include "drivables/Rotorcraft.h"
#include "dynamics/RotorcraftDamage.h"
#include <cmath>
#include <cstdlib>
#include <algorithm>

namespace Drivables::FlightAudio
{
	void Update(SessionAudio::State& audio, const Config& config, const Frame& frame, float dt)
	{
		//a balloon moves with the air and a hang glider owns its own silent wind rush
		if (!IsVtolAircraft(config) || IsBalloon(config) || IsHangGlider(config)) return;
		bool rotors = UsesRotorcraftPresentation(config);
		float rotorSpeed = Rotorcraft::Get(frame.vehicle).speed;
		bool on = rotorSpeed > 0.01f && frame.phase == 0;
		float spd = config.topSpeed > 1.0f ? fabsf(frame.speed) / config.topSpeed : 0;
		if (spd > 1.0f) spd = 1.0f;
		float gap = frame.authority ? frame.groundGap : 1000.0f;
		float nearGround = gap < 300.0f ? 1.0f - gap / 300.0f : 0;
		//wind rises with airspeed and again down low where speed reads fastest
		if (on && audio.sndFlightWind.soundKey == 0xFFFFFFFF)
			StartLoopFile(&audio.sndFlightWind,
				"Data\\Sound\\fx\\drivables\\vertibird\\wind\\", 0);
		SetLoopVolDb(audio.sndFlightWind, !on || spd < 0.05f ? -100.0f
			: -22.0f + spd * 22.0f + nearGround * 4.0f);
		RotorcraftDamage::Performance damage = RotorcraftDamage::Evaluate(
			frame.health, frame.damageTime, rotorSpeed, true, frame.vehicle);
		if (on && rotors && audio.sndFlightRattle.soundKey == 0xFFFFFFFF)
			StartLoopFile(&audio.sndFlightRattle,
				"Data\\Sound\\fx\\drivables\\vertibird\\airframe\\", 0);
		float rattleDb = spd < 0.55f ? -100.0f : -18.0f + (spd - 0.55f) * 40.0f;
		if (damage.rattle > 0.01f)
			rattleDb = (std::max)(rattleDb, -20.0f + 14.0f * damage.rattle);
		SetLoopVolDb(audio.sndFlightRattle, on && rotors ? rattleDb : -100.0f);
		//the per-bird rotor owner carries surface wash through shutdown after exit
		if (!rotors) {
			if (on && audio.sndFlightWash.soundKey == 0xFFFFFFFF)
				StartLoopFile(&audio.sndFlightWash,
					"Data\\Sound\\fx\\drivables\\vertibird\\wash\\", 0);
			SetLoopVolDb(audio.sndFlightWash, !on || nearGround <= 0 ? -100.0f
				: -16.0f + nearGround * 16.0f + 40.0f * log10f(rotorSpeed));
		}
		Rotorcraft::SetBank(frame.vehicle, fabsf(frame.roll) / 0.35f);
		if (frame.ai) return;
		//the slap bed carries the beat, a hard bank still gets its accent at half level
		static float s_slapCooldown = 0;
		s_slapCooldown -= dt;
		if (on && rotors && fabsf(frame.roll) > 0.12f && s_slapCooldown <= 0) {
			s_slapCooldown = 1.4f;
			const char* bank = rand() % 10 == 0
				? "Data\\Sound\\fx\\drivables\\vertibird\\cinematic\\"
				: "Data\\Sound\\fx\\drivables\\vertibird\\blade_slap\\";
			PlayAttachedVehicleSoundFixedPitch(bank, 0.5f);
		}
		bool nacelleSound = Rotorcraft::ConsumeNacelleSound(frame.vehicle);
		if (on && nacelleSound)
			PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\vertibird\\nacelle_tilt.wav", 0.3f);
	}

	void UpdateGear(State& state, SessionAudio::State& audio, const Config& config,
		UInt32 vehicle, UInt32 phase, float dt)
	{
		OneBody::GearStatus gear;
		if (!IsVtolAircraft(config) || phase
			|| !std::isfinite(dt) || dt <= 0 || dt > 0.2f
			|| !OneBody::ReadGearStatus(vehicle, gear) || !gear.available) {
			StopLoopHandle(audio.sndGearTravel);
			state.known = false;
			return;
		}
		if (state.retry > 0) state.retry -= dt;
		if (gear.moving) {
			if (audio.sndGearTravel.soundKey == 0xFFFFFFFF && state.retry <= 0
				&& _stricmp(config.sndGearTravel, "none")) {
				StartLoopFile(&audio.sndGearTravel, config.sndGearTravel, 0.65f);
				state.retry = 3.0f;
			}
		}
		else {
			StopLoopHandle(audio.sndGearTravel);
			if (state.known && state.moving && _stricmp(config.sndGearLock, "none"))
				PlayAttachedVehicleSound(config.sndGearLock, 0.8f);
			state.retry = 0;
		}
		state.known = true;
		state.moving = gear.moving;
	}
}
