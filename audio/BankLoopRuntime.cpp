#include "nvse/GameAPI.h"
#include "BankLoopRuntime.h"
#include "LoopApi.h"
#include "RotorcraftAudioState.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstring>
#include <algorithm>
#include <utility>

namespace Drivables::SessionAudio
{
	struct TyreSurfaceFiles
	{
		const char* slow;
		const char* fast;
		const char* detail;
		const char* skid[2];
	};

	struct TyreBankFiles
	{
		TyreSurfaceFiles hard;
		TyreSurfaceFiles loose;
	};

	static const TyreBankFiles kTyreBankFiles[] = {
		{
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\hard_roll_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\hard_roll_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\hard_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\hard_skid_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\hard_skid_b.wav"
				}
			},
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\loose_roll_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\loose_roll_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\loose_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\loose_skid_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_a\\loose_skid_b.wav"
				}
			}
		},
		{
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\hard_roll_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\hard_roll_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\hard_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\hard_skid_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\hard_skid_b.wav"
				}
			},
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\loose_roll_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\loose_roll_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\loose_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\loose_skid_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\car_b\\loose_skid_b.wav"
				}
			}
		},
		{
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\hard_roll_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\hard_roll_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\hard_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\hard_skid_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\hard_skid_b.wav"
				}
			},
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\loose_roll_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\loose_roll_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\loose_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\loose_skid_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\truck\\loose_skid_b.wav"
				}
			}
		},
		{
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\hard_roll_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\hard_roll_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\hard_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\hard_skid_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\hard_skid_b.wav"
				}
			},
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\loose_roll_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\loose_roll_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\loose_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\loose_skid_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\motorcycle\\loose_skid_b.wav"
				}
			}
		},
		{
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\clatter_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\clatter_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\clatter_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\scrub_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\scrub_b.wav"
				}
			},
			{
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\clatter_slow.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\clatter_fast.wav",
				"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\clatter_detail.wav",
				{
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\scrub_a.wav",
					"Data\\Sound\\fx\\drivables\\foley\\tyres\\tracked\\scrub_b.wav"
				}
			}
		}
	};

	static TyreAudio::Bank s_lastPassengerTyreBank = TyreAudio::kNone;
	static unsigned s_tyreCuts = 0;
	constexpr float kAudibleCutDb = -34.0f;		//0.02 linear

	static const TyreBankFiles* TyreFilesFor(TyreAudio::Bank bank)
	{
		if (bank < TyreAudio::kPassengerA || bank > TyreAudio::kTracked) return nullptr;
		return &kTyreBankFiles[(unsigned)bank - (unsigned)TyreAudio::kPassengerA];
	}

	static const TyreSurfaceFiles* TyreSurfaceFor(TyreAudio::Bank bank, UInt8 surface)
	{
		const TyreBankFiles* files = TyreFilesFor(bank);
		if (!files) return nullptr;
		//metal and wood roll like a hard tyre surface
		return surface == 0 ? &files->loose : &files->hard;
	}

	bool VertibirdAudio(const Config& config) { return !_stricmp(config.audioProfile, "vertibird"); }

	unsigned TyreAudibleCuts() { return s_tyreCuts; }

	static bool Live(const SoundHandle& handle) { return handle.soundKey != 0xFFFFFFFF; }

	static void StopTyreLoop(SoundHandle& handle, float lastDb)
	{
		if (Live(handle) && lastDb > kAudibleCutDb) s_tyreCuts++;
		StopLoopHandle(handle);
	}

	static bool RoadLoopsLive(State& state)
	{
		return Live(state.sndRoad) || Live(state.sndRoadFast) || Live(state.sndRoadDetail);
	}

	static bool RoadOutLive(State& state)
	{
		return Live(state.sndRoadOut) || Live(state.sndRoadFastOut) || Live(state.sndRoadDetailOut);
	}

	static void StopRoadOut(State& state, float lastDb)
	{
		StopTyreLoop(state.sndRoadOut, lastDb);
		StopTyreLoop(state.sndRoadFastOut, lastDb);
		StopTyreLoop(state.sndRoadDetailOut, lastDb);
		state.roadOutFiles = nullptr;
	}

	void SilenceTyreLoops(State& state)
	{
		SetLoopVolDb(state.sndRoad, -100.0f);
		SetLoopVolDb(state.sndRoadFast, -100.0f);
		SetLoopVolDb(state.sndRoadDetail, -100.0f);
		SetLoopVolDb(state.sndRoadOut, -100.0f);
		SetLoopVolDb(state.sndRoadFastOut, -100.0f);
		SetLoopVolDb(state.sndRoadDetailOut, -100.0f);
		SetLoopVolDb(state.sndSkid, -100.0f);
		SetLoopVolDb(state.sndDirt, -100.0f);
		//the smoothed levels follow the explicit mute, the next mix must not bring them back
		state.tyreAudio.rollDb = state.tyreAudio.hardDb = state.tyreAudio.softDb = -100.0f;
	}

	//a different file set crosses over on its own handles, the old loops stop once they are silent
	void SetRoadLoopSurface(State& state, const Config& config, UInt8 surface)
	{
		if (!RollSoundEnabled(config) || !UsesTyreContact(config)
			|| surface == state.roadSoundSurface) return;
		state.roadSoundSurface = surface;
		const TyreSurfaceFiles* files = TyreSurfaceFor(state.tyreAudio.bank, surface);
		if (!files) return;
		bool live = RoadLoopsLive(state);
		if (live && state.roadFiles && !strcmp(state.roadFiles, files->slow)) return;
		if (live && RoadOutLive(state) && state.roadOutFiles && !strcmp(state.roadOutFiles, files->slow)) {
			std::swap(state.sndRoad, state.sndRoadOut);
			std::swap(state.sndRoadFast, state.sndRoadFastOut);
			std::swap(state.sndRoadDetail, state.sndRoadDetailOut);
			std::swap(state.roadFiles, state.roadOutFiles);
			TyreAudio::BeginSurfaceSwap(state.tyreAudio, true);
			return;
		}
		if (RoadOutLive(state)) StopRoadOut(state, state.tyreAudio.surfaceFading
			? state.tyreAudio.rollDb + TyreAudio::BlendDb(1.0f - state.tyreAudio.surfaceBlend) : -100.0f);
		if (live) {
			state.sndRoadOut = state.sndRoad;
			state.sndRoadFastOut = state.sndRoadFast;
			state.sndRoadDetailOut = state.sndRoadDetail;
			state.roadOutFiles = state.roadFiles;
			state.sndRoad = state.sndRoadFast = state.sndRoadDetail = SoundHandle();
		}
		StartLoopFile(&state.sndRoad, files->slow, 0);
		StartLoopFile(&state.sndRoadFast, files->fast, 0);
		StartLoopFile(&state.sndRoadDetail, files->detail, 0);
		state.roadFiles = files->slow;
		TyreAudio::BeginSurfaceSwap(state.tyreAudio, false);
	}

	static void RestartTyreSkid(State& state, bool loose, unsigned take)
	{
		const TyreSurfaceFiles* files = TyreSurfaceFor(state.tyreAudio.bank, loose ? 0 : 1);
		if (!files) return;
		SoundHandle& handle = loose ? state.sndDirt : state.sndSkid;
		StopTyreLoop(handle, loose ? state.volDirt : state.volSkid);
		StartLoopFile(&handle, files->skid[take & 1u], 0);
	}

	static void StartVertibirdEngineLoops(State& state)
	{
		if (state.sndIdle.soundKey == 0xFFFFFFFF)
			StartLoopFile(&state.sndIdle, "Data\\Sound\\fx\\drivables\\vertibird\\rotor_idle_lp.wav", 0);
		if (state.sndLow.soundKey == 0xFFFFFFFF)
			StartLoopFile(&state.sndLow, "Data\\Sound\\fx\\drivables\\vertibird\\rotor_cruise_lp.wav", 0);
		if (state.sndHigh.soundKey == 0xFFFFFFFF)
			StartLoopFile(&state.sndHigh, "Data\\Sound\\fx\\drivables\\vertibird\\rotor_strain_lp.wav", 0);
		state.pitchIdle = state.pitchLH = 0;
	}

	//a profile without an audio bank runs silent
	void StartFallbackEngineLoops(State& state, const Config& config)
	{
		if (VertibirdAudio(config)) StartVertibirdEngineLoops(state);
	}

	static RotorcraftAudio::Output VertibirdMix(const Config& config, float rpm, float throttle, float torqueNorm,
		float clutch)
	{
		RotorcraftAudio::Input input;
		input.rpm = rpm;
		input.idleRPM = config.engineIdleRPM;
		input.redlineRPM = config.engineRedlineRPM;
		input.throttle = throttle;
		input.torqueNorm = torqueNorm;
		input.clutch = clutch;
		return RotorcraftAudio::Mix(input);
	}

	void StartBeds(State& state, const Config& config, bool profileAudio, UInt32 refID, UInt8 surface)
	{
		if (!profileAudio && !UsesRotorcraftPresentation(config)) StartFallbackEngineLoops(state, config);
		if (RollSoundEnabled(config)) {
			if (UsesTyreContact(config)) {
				StopTyreLoop(state.sndSkid, state.volSkid);
				StopTyreLoop(state.sndDirt, state.volDirt);
				TyreAudio::Bank bank = TyreAudio::SelectBank(config.motorcycle != 0,
					config.tracked != 0, config.mass, (unsigned)rand(), s_lastPassengerTyreBank);
				if (bank == TyreAudio::kPassengerA || bank == TyreAudio::kPassengerB)
					s_lastPassengerTyreBank = bank;
				TyreAudio::Begin(state.tyreAudio, bank, (unsigned)rand() ^ refID);
				state.roadSoundSurface = 0xFF;
				SetRoadLoopSurface(state, config, surface);
				Log("sim: tyre bank %s", TyreAudio::BankName(bank));
			}
			else state.tyreAudio = TyreAudio::State();
			if (state.sndWind.soundKey == 0xFFFFFFFF) StartLoopFile(&state.sndWind, "Data\\Sound\\fx\\drivables\\wind.wav", 0);
		}
		if (config.hoverBike) {
			if (!SoundDisabled(config.sndHoverStrain) && state.sndHoverStrain.soundKey == 0xFFFFFFFF) {
				StartLoopFile(&state.sndHoverStrain, config.sndHoverStrain, 0);
				SetLoopVolDb(state.sndHoverStrain, -100.0f);
			}
			if (!SoundDisabled(config.sndBrake) && state.sndBrake.soundKey == 0xFFFFFFFF) {
				StartLoopFile(&state.sndBrake, config.sndBrake, 0);
				SetLoopVolDb(state.sndBrake, -100.0f);
			}
		}
	}

	void SeedMix(State& state, const Config& config, bool profileAudio, float rpm)
	{
		if (!profileAudio && VertibirdAudio(config)) {
			RotorcraftAudio::Output mix = VertibirdMix(config, rpm, 0, 0, 1);
			state.volIdle = mix.idleDb;
			state.volLow = mix.cruiseDb;
			state.volHigh = mix.strainDb;
		}
		else {
			state.volIdle = -23.0f;
			state.volLow = -14.6f;
			state.volHigh = -15.0f;
		}
		state.volSkid = -100.0f; state.volDirt = -100.0f;
		state.volHoverStrain = state.volHoverBrake = -100.0f;
		state.pitchIdle = 0; state.pitchLH = VertibirdAudio(config) ? 0 : -23.0f;
		state.pitchSkid = 0; state.pitchDirt = 0;
	}

	MixLevels UpdateMix(State& state, const Config& config, const MixInput& input, float dt)
	{
		const bool tyreContact = UsesTyreContact(config);
		float throttle = input.throttle, brake = input.brake;
		bool boosting = input.boosting;
		float mps = fabsf(input.speed) / 70.0f;	//audio curves use metres per second, about 70 game units per metre

		if (input.engineOn && !input.exiting && !input.profileAudio
			&& !UsesRotorcraftPresentation(config)) {
			if (VertibirdAudio(config)) {
				RotorcraftAudio::Output mix = VertibirdMix(config, input.rpm, throttle, input.torqueNorm, input.clutch);
				state.volIdle = Approach(state.volIdle, mix.idleDb, 8.0f, dt);
				state.volLow = Approach(state.volLow, mix.cruiseDb, 8.0f, dt);
				state.volHigh = Approach(state.volHigh, mix.strainDb, 8.0f, dt);
				state.pitchIdle = state.pitchLH = 0;
			}
			else {
				state.pitchIdle = Approach(state.pitchIdle, Remap(input.rpm, 1000.0f, 4000.0f, 0, 70.0f), 5.0f, dt);
				state.pitchLH = Approach(state.pitchLH, Remap(input.rpm, boosting ? 0 : 800.0f, 6300.0f, -23.0f, boosting ? 72.0f : 57.0f), 5.0f, dt);
				if (PitchSoundEnabled(config)) {
					SetLoopPitchPct(state.sndIdle, state.pitchIdle);
					SetLoopPitchPct(state.sndLow, state.pitchLH);
					SetLoopPitchPct(state.sndHigh, state.pitchLH);
				}
				state.volIdle = Approach(state.volIdle, Remap(input.rpm, 100.0f, 1700.0f, -13.0f, -23.0f) + config.idleBase, 5.0f, dt);
				state.volLow = Approach(state.volLow, Remap(input.rpm, 0, 3500.0f, -14.6f, -6.6f) + config.lowBase, 5.0f, dt);
				float highT = input.rpm < 4900.0f ? Remap(input.rpm, 0, 1500.0f, -12.0f, -4.0f) : Remap(input.rpm, 4900.0f, 6300.0f, -4.0f, -8.0f);
				state.volHigh = throttle != 0 ? Approach(state.volHigh, highT + config.highBase, 15.0f, dt)
					: Approach(state.volHigh, -15.0f + config.highBase, 5.0f, dt);
			}
			SetLoopVolDb(state.sndIdle, state.volIdle);
			SetLoopVolDb(state.sndLow, state.volLow);
			SetLoopVolDb(state.sndHigh, state.volHigh);
		}

		//log-law rolling and wind beds through the accepted anchors: road -13.2 at 2
		//and -7.2 at 15, wind -35.3 at 0.95 and -3.0 at 24, no piecewise elbows
		float roadDb = -15.26f + 2.978f * logf(mps > 0.1f ? mps : 0.1f) + config.roadBase;
		if (mps < 2.0f) roadDb += Remap(mps, 0.1f, 2.0f, -22.0f, 0);
		bool tyreAudible = tyreContact && RollSoundEnabled(config)
			&& state.tyreAudio.bank != TyreAudio::kNone && !input.airborne && input.mountPhase == 0;
		if (!tyreAudible || mps < 0.1f) roadDb = -100.0f;
		float windCurve = -34.79f + 10.0f * logf(mps > 0.95f ? mps : 0.95f);
		if (windCurve > 0) windCurve = 0;
		float windDb = mps < 0.95f ? -100.0f : windCurve + config.windBase;
		SetLoopVolDb(state.sndWind, windDb);

		//squeal from slip energy, kilowatts of friction scrub per surface family
		float driftP = 0;
		float hardDrift = 0, softDrift = 0;
		if (tyreContact && input.load > 1.0f) {
			for (int w = 0; w < 4; w++) {
				float kw = input.wheel[w].slipPower * 0.001f;
				if (input.wheel[w].surface == 0) softDrift += kw;
				else hardDrift += kw;
			}
			driftP = hardDrift + softDrift;
		}
		TyreAudio::Input tyreInput;
		tyreInput.dt = dt;
		tyreInput.speed = mps;
		tyreInput.roadDb = roadDb;
		tyreInput.hardSlipKW = hardDrift;
		tyreInput.softSlipKW = softDrift;
		tyreInput.skidBaseDb = config.skidBase;
		tyreInput.active = tyreAudible;
		//orphaned outgoing loops (a reset dropped the fade) leave through a silent frame
		if (RoadOutLive(state) && !state.tyreAudio.surfaceFading) {
			state.tyreAudio.surfaceFading = true;
			state.tyreAudio.surfaceBlend = 1.0f;
			state.tyreAudio.outgoingSilent = false;
		}
		TyreAudio::Output tyre = TyreAudio::Step(state.tyreAudio, tyreInput);
		if (tyre.retireOutgoing) StopRoadOut(state, -100.0f);
		if (tyre.startHard) RestartTyreSkid(state, false, tyre.hardTake);
		if (tyre.startSoft) RestartTyreSkid(state, true, tyre.softTake);
		if (tyre.stopHard) StopTyreLoop(state.sndSkid, state.volSkid);
		if (tyre.stopSoft) StopTyreLoop(state.sndDirt, state.volDirt);
		SetLoopVolDb(state.sndRoad, tyre.slowDb);
		SetLoopVolDb(state.sndRoadFast, tyre.fastDb);
		SetLoopVolDb(state.sndRoadDetail, tyre.detailDb);
		SetLoopVolDb(state.sndRoadOut, tyre.slowOutDb);
		SetLoopVolDb(state.sndRoadFastOut, tyre.fastOutDb);
		SetLoopVolDb(state.sndRoadDetailOut, tyre.detailOutDb);
		state.volSkid = tyre.hardSkidDb;
		state.volDirt = tyre.softSkidDb;
		SetLoopVolDb(state.sndSkid, state.volSkid);
		SetLoopVolDb(state.sndDirt, state.volDirt);

		if (config.hoverBike) {
			float lateralG = fabsf(input.accelerationLat) / 9.80665f;
			float strain = (lateralG - 0.08f) / 0.52f;
			if (UsesHoverBikeThrusters(config) && boosting) strain = (std::max)(strain, .85f);
			if (strain < 0) strain = 0; else if (strain > 1) strain = 1;
			if (brake < 0) brake = 0; else if (brake > 1) brake = 1;
			float strainTarget = input.engineOn && strain > 0
				? (VertibirdAudio(config) ? -30.0f : -34.0f) + strain * 24.0f : -100.0f;
			float brakeTarget = input.engineOn && brake > 0.03f ? -32.0f + sqrtf(brake) * 22.0f : -100.0f;
			state.volHoverStrain = Approach(state.volHoverStrain, strainTarget,
				strainTarget > -90.0f ? 18.0f : 5.0f, dt);
			state.volHoverBrake = Approach(state.volHoverBrake, brakeTarget,
				brakeTarget > -90.0f ? 20.0f : 8.0f, dt);
			SetLoopVolDb(state.sndHoverStrain, state.volHoverStrain);
			SetLoopVolDb(state.sndBrake, state.volHoverBrake);
		}

		return { roadDb, windDb, driftP, mps };
	}
}
