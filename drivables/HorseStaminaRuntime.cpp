#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "HorseStaminaRuntime.h"
#include "HorseVoice.h"
#include "MountNoun.h"
#include "Config.h"
#include "LivingMount.h"
#include "HorseGaitPolicy.h"
#include "MountSwimPolicy.h"
#include "HorseCoat.h"
#include "HorseSweatEffort.h"
#include "HorseOwnership.h"
#include "HorseCrap.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "HudApi.h"
#include "Log.h"
#include <map>
#include <cmath>

namespace Drivables
{
	void PlayOneShotVol(const char* file, float volume, const NiVector3* at);
	void CornerMessage(const char* message);
	bool HorsePettingActive(UInt32 refID);
}

namespace Drivables::HorseStaminaRuntime
{

	struct RestingHorseStamina
	{
		UInt32 tick = 0;
		float current = kHorseStaminaCapacity;
		float restSeconds = 0;
		HorseStamina::State cues;
	};

	static std::map<UInt32, RestingHorseStamina> s_restingHorseStamina;
	static UInt32 s_restingRecoveryHorse = 0;
	static float s_restingRecoveryTimer = 0;
	static bool s_horseStaminaHudShown = false;
	static bool s_horseStaminaHudMissingLogged = false;
	static UInt8* s_horseStaminaHudRoot = nullptr;
	static int s_horseStaminaHudPixels = -1;
	static int s_horseStaminaHudMode = -1;
	static int s_horseStaminaHudGait = -1;
	static int s_horseStaminaHudAlpha = -1;
	constexpr float kHorseStaminaHudWidth = 112.0f;

	static HorseStamina::Params HorseStaminaParams(const Config& c, UInt32 refID)
	{
		HorseStamina::Params p;
		p.drainLow = c.mountStaminaDrainLow;
		p.drainHigh = c.mountStaminaDrainHigh;
		p.regenIdle = c.mountStaminaRegenIdle;
		p.regenMoving = c.mountStaminaRegenMoving;
		p.regenDelay = c.mountStaminaRegenDelay;
		p.resumeFraction = c.mountStaminaResume;
		auto experience = HorseOwnership::Experience(refID);
		float drain = HorseExperiencePolicy::Drain(experience);
		float recovery = HorseExperiencePolicy::Recovery(experience);
		p.drainLow *= drain;
		p.drainHigh *= drain;
		p.regenIdle *= recovery;
		p.regenMoving *= recovery;
		return p;
	}

	void HideHUD()
	{
		UInt8* root = HudRootTile();
		if (!s_horseStaminaHudShown && root == s_horseStaminaHudRoot) return;
		if (UInt8* panel = HudTileChild(root, "vehHorseStamina")) {
			((Tile*)panel)->EndGradualSetFloat(kTileValue_alpha);
			TileFloat(panel, "alpha", 0);
			TileFloat(panel, "visible", 0);
		}
		if (s_horseStaminaHudShown) Log("hud: horse stamina hidden");
		s_horseStaminaHudShown = false;
		s_horseStaminaHudRoot = root;
		s_horseStaminaHudPixels = -1;
		s_horseStaminaHudMode = -1;
		s_horseStaminaHudAlpha = -1;
		s_horseStaminaHudGait = -1;
	}

	static void UpdateHorseStaminaHUD(float fraction, bool exhausted, const Config& config,
		UInt32 refID, unsigned gait = HorseGaitPolicy::kDefaultRung)
	{
		UInt8* root = HudRootTile();
		if (!root) {
			s_horseStaminaHudRoot = nullptr;
			s_horseStaminaHudShown = false;
			s_horseStaminaHudPixels = -1;
			s_horseStaminaHudMode = -1;
			s_horseStaminaHudAlpha = -1;
			return;
		}
		if (root != s_horseStaminaHudRoot) {
			s_horseStaminaHudRoot = root;
			s_horseStaminaHudShown = false;
			s_horseStaminaHudPixels = -1;
			s_horseStaminaHudMode = -1;
			s_horseStaminaHudAlpha = -1;
		}
		UInt8* panel = HudTileChild(root, "vehHorseStamina");
		if (!panel) {
			if (!s_horseStaminaHudMissingLogged) {
				s_horseStaminaHudMissingLogged = true;
				Log("hud: horse stamina prefab tile missing");
			}
			return;
		}
		s_horseStaminaHudMissingLogged = false;
		if (!s_horseStaminaHudShown) {
			s_horseStaminaHudShown = true;
			TileFloat(panel, "visible", 1);
			Log("hud: horse stamina shown");
		}
		fraction = std::isfinite(fraction) ? HorseStamina::Clamp(fraction, 0, 1) : 0;
		int alpha = !exhausted && fraction >= 0.9999f && gait == HorseGaitPolicy::kDefaultRung ? 0 : 255;
		if (alpha != s_horseStaminaHudAlpha) {
			Tile* tile = (Tile*)panel;
			float from = ThisCall<float>(kAddr_TileGetFloat, tile, kTileValue_alpha);
			tile->EndGradualSetFloat(kTileValue_alpha);
			if (s_horseStaminaHudAlpha < 0) TileFloat(panel, "alpha", (float)alpha);
			else tile->StartGradualSetFloat(kTileValue_alpha, from, (float)alpha,
				alpha ? 0.15f : 1.0f);
			s_horseStaminaHudAlpha = alpha;
		}
		int pixels = (int)(fraction * kHorseStaminaHudWidth + 0.5f);
		if (pixels != s_horseStaminaHudPixels) {
			s_horseStaminaHudPixels = pixels;
			TileFloat(HudTileChild(panel, "vehHorseStaminaFill"), "width", (float)pixels);
		}
		float low = HorseStamina::Sanitize(HorseStaminaParams(config, refID)).resumeFraction;
		int mode = exhausted ? 2 : fraction <= low ? 1 : 0;
		if (mode != s_horseStaminaHudMode) {
			s_horseStaminaHudMode = mode;
			TileFloat(panel, "user1", exhausted ? 0.5f : mode == 1 ? 0.35f : 0.18f);
		}
		if ((int)gait != s_horseStaminaHudGait) {
			s_horseStaminaHudGait = (int)gait;
			TileFloat(panel, "user2", (float)gait);
		}
	}

	static float RestoreHorseStaminaWhileAway(Actor* horse, const Config& c,
		float& current)
	{
		current = kHorseStaminaCapacity;
		auto it = s_restingHorseStamina.find(horse ? horse->refID : 0);
		if (it == s_restingHorseStamina.end()) return 0;
		RestingHorseStamina rest = it->second;
		s_restingHorseStamina.erase(it);
		float elapsed = (float)(GetTickCount() - rest.tick) * 0.001f;
		current = HorseStamina::RestoredCurrent(rest.current, kHorseStaminaCapacity,
			rest.restSeconds, elapsed, HorseStaminaParams(c, horse->refID));
		Log("mount: stamina rested %.1fs, %.1f/%.1f%s", elapsed,
			current, kHorseStaminaCapacity,
			current > rest.current + 0.01f ? " restored" : "");
		return rest.restSeconds + elapsed;
	}

	void Begin(HorseStamina::State& state, Actor* horse, const Config& config,
		bool playerRide, UInt32 hudRefID)
	{
		state = HorseStamina::State();
		if (!config.mountStamina) {
			s_restingHorseStamina.erase(horse ? horse->refID : 0);
			if (playerRide) HideHUD();
			return;
		}
		if (!horse) {
			if (playerRide) HideHUD();
			Log("mount: stamina unavailable for null mount");
			return;
		}
		HorseStamina::State previousCues;
		auto resting = s_restingHorseStamina.find(horse->refID);
		if (resting != s_restingHorseStamina.end() && s_restingRecoveryHorse == horse->refID)
			previousCues = resting->second.cues;
		float current = kHorseStaminaCapacity;
		float restCredit = RestoreHorseStaminaWhileAway(horse, config, current);
		HorseStamina::Begin(state, current, kHorseStaminaCapacity);
		state.breathCueCooldown = previousCues.breathCueCooldown;
		state.refusalCueCooldown = previousCues.refusalCueCooldown;
		state.effortSeconds = previousCues.effortSeconds;
		state.recoveryCues = previousCues.recoveryCues;
		state.settlingSnort = previousCues.settlingSnort;
		state.cueCycle = previousCues.cueCycle;
		if (s_restingRecoveryHorse == horse->refID) s_restingRecoveryHorse = 0;
		HorseStamina::Params p = HorseStamina::Sanitize(HorseStaminaParams(config, horse->refID));
		if (restCredit > 0)
			state.restSeconds = restCredit < p.regenDelay
				? restCredit : p.regenDelay;
		if (playerRide)
			UpdateHorseStaminaHUD(current / kHorseStaminaCapacity,
				state.exhausted, config, hudRefID);
		Log("mount: stamina begins %.1f/%.1f%s", current, kHorseStaminaCapacity,
			state.exhausted ? " exhausted" : "");
	}

	void Remember(Actor* horse, const Config& config, const HorseStamina::State& state, bool playerRide)
	{
		if (!horse) return;
		if (horse->GetDead() || !config.mountStamina
			|| state.current >= kHorseStaminaCapacity - 0.01f) {
			s_restingHorseStamina.erase(horse->refID);
			return;
		}
		RestingHorseStamina& rest = s_restingHorseStamina[horse->refID];
		rest.tick = GetTickCount();
		rest.current = HorseStamina::Clamp(state.current,
			0, kHorseStaminaCapacity);
		rest.restSeconds = state.restSeconds;
		rest.cues = state;
		if (playerRide) {
			s_restingRecoveryHorse = horse->refID;
			s_restingRecoveryTimer = 0;
		}
	}

	float Resting(Actor* horse, const Config& config, float* restCredit)
	{
		if (restCredit) *restCredit = 0;
		if (!config.mountStamina || !horse) return kHorseStaminaCapacity;
		auto found = s_restingHorseStamina.find(horse->refID);
		if (found == s_restingHorseStamina.end()) return kHorseStaminaCapacity;
		const RestingHorseStamina& rest = found->second;
		float elapsed = (float)(GetTickCount() - rest.tick) * 0.001f;
		if (restCredit) *restCredit = rest.restSeconds + elapsed;
		return HorseStamina::RestoredCurrent(rest.current, kHorseStaminaCapacity,
			rest.restSeconds, elapsed, HorseStaminaParams(config, horse->refID));
	}

	float Feed(Actor* horse, float amount, const Config& config)
	{
		if (!config.mountStamina || !horse) return kHorseStaminaCapacity;
		auto found = s_restingHorseStamina.find(horse->refID);
		if (found == s_restingHorseStamina.end()) return kHorseStaminaCapacity;
		float restCredit = 0;
		float current = Resting(horse, config, &restCredit);
		current = HorseStamina::Clamp(current + amount, 0, kHorseStaminaCapacity);
		if (current >= kHorseStaminaCapacity - 0.01f) {
			s_restingHorseStamina.erase(found);
			return kHorseStaminaCapacity;
		}
		HorseStamina::Params params = HorseStamina::Sanitize(HorseStaminaParams(config, horse->refID));
		found->second.tick = GetTickCount();
		found->second.current = current;
		found->second.restSeconds = restCredit < params.regenDelay
			? restCredit : params.regenDelay;
		return current;
	}

	static void PlayHorseStaminaCue(const HorseStamina::CueOutput& cues,
		unsigned refID)
	{
		const char* path = nullptr;
		float gain = cues.gain;
		if (cues.snort) path = "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\pet.wav";
		else if (cues.longBreath) {
			path = "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\breathing\\breathing_01.wav";
			if (!cues.recovery) gain *= 0.65f;
		}
		else if (cues.refusal) path = "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\nose.wav";
		else if (cues.shortBreath) {
			path = cues.breathVariant
				? "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\breathing\\breathing_03.wav"
				: "Data\\Sound\\fx\\drivables\\hap_horse\\idle\\breathing\\breathing_02.wav";
			if (!cues.recovery) gain *= cues.breathVariant ? 0.90f : 0.55f;
		}
		if (!path) return;
		HorseVoice::Play(refID, path, gain, HorseVoice::Recovery, cues.longBreath ? 7.3f
			: cues.shortBreath ? 3.9f : 1.7f);
	}


	void UpdateResting(float dt, bool gameplay, const Config& config, bool recoverySounds)
	{
		if (!s_restingRecoveryHorse || !gameplay || !std::isfinite(dt) || dt <= 0) return;
		s_restingRecoveryTimer += dt;
		if (s_restingRecoveryTimer < 0.1f) return;
		float elapsed = s_restingRecoveryTimer;
		s_restingRecoveryTimer = 0;
		UInt32 refID = s_restingRecoveryHorse;
		auto found = s_restingHorseStamina.find(refID);
		TESForm* form = LookupForm(refID);
		Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (found == s_restingHorseStamina.end() || !horse || horse->IsDeleted()
			|| horse->GetDead() || horse->GetDisabled() || !horse->GetRefNiNode()
			|| !player || !player->parentCell
			|| !horse->parentCell || !recoverySounds) {
			if (found != s_restingHorseStamina.end()) found->second.cues = {};
			s_restingRecoveryHorse = 0;
			return;
		}
		float x = horse->position.x - player->position.x;
		float y = horse->position.y - player->position.y;
		float z = horse->position.z - player->position.z;
		bool sameSpace = horse->parentCell == player->parentCell
			|| (!horse->parentCell->IsInterior() && !player->parentCell->IsInterior()
				&& horse->parentCell->worldSpace == player->parentCell->worldSpace);
		bool withinReach = sameSpace && x*x + y*y + z*z <= 800.0f * 800.0f;
		if (!withinReach) {
			found->second.cues = {};
			s_restingRecoveryHorse = 0;
			return;
		}
		HorseStamina::Input input;
		input.dt = elapsed;
		input.grounded = withinReach && !VehicleBusy(refID);
		input.swimming = horse->inWater || horse->isSwimming;
		input.panic = horse->IsInCombat(false) || player->pcInCombat;
		input.actionLocked = HorsePettingActive(refID) || HorseCrap::Busy(refID);
		HorseStamina::Output stamina;
		stamina.valid = true;
		stamina.current = Resting(horse, config);
		stamina.fraction = stamina.current / kHorseStaminaCapacity;
		HorseStamina::CueOutput cues = HorseStamina::StepCues(found->second.cues, input, stamina);
		if (!found->second.cues.recoveryCues && found->second.cues.effortSeconds < 3)
			s_restingRecoveryHorse = 0;
		float distance = std::sqrt(x*x + y*y + z*z);
		cues.gain *= distance <= 240 ? 1.0f : HorseStamina::Clamp((800 - distance) / 560, 0, 1);
		PlayHorseStaminaCue(cues, refID);
	}

	static void ObserveSweat(const LivingMount::Input& command, const Config& config, const Frame& frame)
	{
		float effort = 0;
		if (frame.grounded && !frame.swimming && !frame.actionLocked && command.forward > 0) {
			float rungs[HorseGaitPolicy::kRungs];
			HorseGaitPolicy::Caps(config, rungs);
			effort = HorseSweatEffort::FromSpeed(frame.speed, rungs[1], rungs[2], config.topSpeed);
		}
		//the coat sampler also requires observed movement; stamina settings do not gate sweat
		HorseCoat::Exertion(frame.refID, effort, frame.dt);
	}

	HorseStamina::Output Update(HorseStamina::State& state, LivingMount::Input& command,
		UInt8& gait, const Config& config, const Frame& frame)
	{
		ObserveSweat(command, config, frame);
		HorseStamina::Output out;
		out.sprintAllowed = command.sprint;
		if (!config.mountStamina) {
			state = HorseStamina::State();
			if (frame.playerRide) HideHUD();
			return out;
		}
		if (!state.initialized)
			HorseStamina::Begin(state,
				kHorseStaminaCapacity, kHorseStaminaCapacity);
		float normalTop = HorseGaitPolicy::NormalTop(config);
		bool ladder = HorseGaitPolicy::LadderActive(config, frame.gaitLadder);
		float freeTop = HorseGaitPolicy::FreeTop(config, frame.gaitLadder);
		HorseStamina::Input input;
		input.current = state.current;
		input.maximum = kHorseStaminaCapacity;
		input.speed = frame.speed;
		input.normalTop = freeTop;
		input.trotTop = ladder ? normalTop : 0;
		input.sprintTop = config.topSpeed * HorseExperiencePolicy::Speed(
			HorseOwnership::Experience(frame.refID));
		input.walkTop = config.animSpeedBase;
		input.forward = command.forward;
		input.dt = frame.dt;
		input.sprintRequested = command.sprint || command.cap > freeTop + 1;
		input.grounded = frame.grounded;
		input.swimming = frame.swimming;
		input.actionLocked = frame.actionLocked;
		input.panic = frame.panic;
		input.recoverySounds = frame.recoverySounds;
		HorseStamina::Params staminaParams = HorseStaminaParams(config, frame.refID);
		if (frame.swimming) {
			freeTop = MountSwimPolicy::Speed(config.mountSwimSpeed);
			input.normalTop = freeTop;
			input.sprintTop = freeTop * MountSwimPolicy::Multiplier(config.mountSwimSprintMult);
			input.sprintRequested = config.mountSwimSprint && command.sprint;
			input.swimSprint = config.mountSwimSprint && frame.playerRide;
			input.swimDrain = HorseStamina::SafeRate(config.mountSwimStaminaDrain, 0.03f)
				* HorseExperiencePolicy::Drain(HorseOwnership::Experience(frame.refID));
			if (std::isfinite(frame.drainScale) && frame.drainScale > 0 && frame.drainScale != 1.0f) {
				float scale = HorseStamina::Clamp(frame.drainScale, 0.5f, 4.0f);
				input.swimDrain *= scale;
			}
		}
		if (!frame.playerRide && frame.race)
			staminaParams = HorseStamina::RaceParams(staminaParams);
		if (std::isfinite(frame.drainScale) && frame.drainScale > 0 && frame.drainScale != 1.0f) {
			float scale = HorseStamina::Clamp(frame.drainScale, 0.5f, 4.0f);
			staminaParams.drainLow *= scale;
			staminaParams.drainHigh *= scale;
		}
		out = HorseStamina::Step(state, staminaParams, input);
		HorseStamina::CueOutput cues = HorseStamina::StepCues(
			state, input, out);
		//a spent horse keeps the free gait, the reins above it are refused
		if (!out.sprintAllowed) {
			if (command.cap > freeTop) command.cap = freeTop;
			else if (command.cap <= 0 && command.sprint) { command.cap = freeTop; if (!frame.playerRide) command.forward = 1; }
			command.sprint = false;
		}
		PlayHorseStaminaCue(cues, frame.refID);
		if (out.becameExhausted) {
			if (frame.playerRide && !frame.swimming && gait > HorseGaitPolicy::kDefaultRung) gait = HorseGaitPolicy::kDefaultRung;
			Log("mount: stamina exhausted at %.0f u/s", std::fabs(frame.speed));
			if (frame.playerRide) {
				char message[64];
				CornerMessage(MountNoun::Expand("{Mount} is exhausted.", config.mountNoun, message));
			}
		}
		else if (out.recovered)
			Log("mount: stamina sprint rearmed at %.0f%%", out.fraction * 100.0f);
		if (frame.playerRide) UpdateHorseStaminaHUD(out.fraction, state.exhausted, config, frame.refID, ladder ? gait : HorseGaitPolicy::kDefaultRung);
		return out;
	}

	void Forget(UInt32 refID) { s_restingHorseStamina.erase(refID); }

	void Reset()
	{
		s_restingHorseStamina.clear();
		s_restingRecoveryHorse = 0;
		s_restingRecoveryTimer = 0;
	}
}
