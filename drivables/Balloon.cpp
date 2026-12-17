#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameSound.h"
#include "nvse/GameTasks.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/HudApi.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/RideControls.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/VehicleServiceTransactions.h"
#include "drivables/EngineDemandAccess.h"
#include "drivables/NativeUI.h"
#include "drivables/Log.h"
#include "drivables/TempParticle.h"
#include "audio/LoopApi.h"
#include "audio/CueApi.h"
#include "dynamics/BalloonDynamics.h"
#include "dynamics/BalloonSwing.h"
#include "drivables/Balloon.h"
#include "drivables/BalloonCanvas.h"
#include "drivables/BalloonIdle.h"
#include "drivables/Records.h"
#include "drivables/VehiclePersistence.h"
#include <cmath>
#include <cstdio>

namespace Drivables::Balloon {
	constexpr float kHidden = 0.001f;
	constexpr float kVentLift = 45.0f; //units the crown panel rises fully open
	constexpr float kGroundedGap = 40.0f; //support gap of a basket standing on the ground
	constexpr float kAloftSpan = 300.0f; //units over the grounded gap the basket hangs free
	constexpr float kEnvelopeHeight = 900.0f; //units from the basket floor to the envelope's middle
	constexpr float kAmbientC = 25.0f; //the gauge reads envelope heat over a desert day
	constexpr unsigned kMemorySlots = 8;
	static const char* const kBurnerLoop = "Data\\Sound\\fx\\drivables\\balloon\\burner_lp.wav";
	static const char* const kBurnerStart = "Data\\Sound\\fx\\drivables\\balloon\\burner_start\\";
	static const char* const kBurnerStop = "Data\\Sound\\fx\\drivables\\balloon\\burner_stop\\";
	static const char* const kVentLoop = "Data\\Sound\\fx\\drivables\\balloon\\vent_lp.wav";
	static const char* const kCreaks = "Data\\Sound\\fx\\drivables\\balloon\\creak\\";
	static const char* const kNoFuel = "Data\\Sound\\fx\\drivables\\balloon\\no_fuel.wav";
	static const char* const kBumps = "Data\\Sound\\fx\\drivables\\balloon\\basket_bump\\";
	static const char* const kLandings = "Data\\Sound\\fx\\drivables\\balloon\\basket_land\\";
	static const char* const kDust = "drivables\\effects\\horse_hoof_dust_fast.nif";
	constexpr float kTouchQuiet = 0.4f; //m/s of arrival the wicker takes without a sound
	constexpr float kTouchDust = 1.2f;
	constexpr float kTouchHard = 3.0f;
	constexpr float kBasketHalf = 55.0f; //units from the basket's middle to a corner post

	struct Memory {
		UInt32 hull = 0;
		BalloonDynamics::State state;
		BalloonSwing::State swing;
		float aloft = 0;
		float airX = 0, airY = 0, airZ = 0; //m/s, the air the basket meets
		float windX = 0, windY = 0; //m/s, the weather wind at the envelope's height
		bool assisting = false;
	};

	struct View {
		bool valid = false;
		float height = 0, climb = 0, heat = 0, floatHeat = 0, burner = 0, vent = 0, integrity = 1;
		float fuel = 0, fuelCap = 0; //flamer fuel rounds in the burner tanks
		bool heightValid = false;
	};

	static Memory s_memory[kMemorySlots];
	static unsigned s_memoryCursor = 0;
	static UInt32 s_hullID = 0;
	static bool s_burnerWanted = false, s_ventWanted = false, s_burnerHeld = false;
	static float s_creep = 0, s_forwardX = 0, s_forwardY = 1; //the pilot's push, -1..1 along the basket's heading
	static bool s_grounded = true;
	static float s_fuel = 0;
	static float s_messageWait = 0, s_resting = 0, s_time = 0;
	static float s_creakWait = 4.0f, s_logWait = 0;
	static UInt8 s_damageStage = 0;
	static NiNode* s_ventRoot = nullptr; //identity only, never dereferenced
	static float s_ventBase = 0;
	static Sound s_burnerSound, s_ventSound;
	static NiPointLight* s_light = nullptr;
	static bool s_lightVisible = false, s_queued = false;
	static UInt32 s_sceneIdentity = 0;
	static float s_lightTimer = 0, s_queueGrace = 0;
	static View s_view;

	struct Touchdown {
		bool pending = false;
		float sink = 0, drift = 0; //m/s
	};

	static Touchdown s_touchdown;
	static float s_lastSink = 0;

	struct FlightLog {
		bool aloft = false;
		float seconds = 0;
		NiVector3 start = {};
	};

	static FlightLog s_flight;
	static BalloonCanvas::State s_canvas;
	static bool s_dustTried = false, s_dustReady = false;

	static Memory* Recall(UInt32 hull)
	{
		for (Memory& m : s_memory)
			if (hull && m.hull == hull) return &m;
		return nullptr;
	}

	static Memory& Remember(UInt32 hull, const BalloonDynamics::Params& p, unsigned passengers)
	{
		if (Memory* m = Recall(hull)) return *m;
		Memory& m = s_memory[s_memoryCursor++ % kMemorySlots];
		m.hull = hull;
		BalloonDynamics::Begin(m.state, p, passengers);
		return m;
	}

	//Sky: weather wind speed 0..1 at +0xCC, rewritten every frame, direction in radians at +0xD0
	static void Wind(const BalloonDynamics::Params& p, float& x, float& y)
	{
		x = y = 0;
		UInt8* sky = *(UInt8**)0x11DEA20;
		if (!sky) return;
		float speed = *(float*)(sky + 0xCC), direction = *(float*)(sky + 0xD0);
		if (!std::isfinite(speed) || !std::isfinite(direction)) return;
		speed = BalloonDynamics::Clamp(speed, 0, 1) * p.windDrift;
		x = std::sin(direction) * speed;
		y = std::cos(direction) * speed;
	}

	//the weather wind's share this many units over the ground, the same rise the model drifts with
	static float WindShare(const BalloonDynamics::Params& p, float height)
	{
		float share = p.windHeight > 0 ? BalloonDynamics::Clamp(height / p.windHeight, 0, 1) : 1.0f;
		return share * share * (3.0f - 2.0f * share);
	}

	void StillAir(const BalloonDynamics::Params& p, float height, float& x, float& y)
	{
		Wind(p, x, y);
		float share = WindShare(p, height);
		x *= share;
		y *= share;
	}

	bool Heat(UInt32 hullID, float& heat)
	{
		const Memory* m = Recall(hullID);
		if (!m) return false;
		heat = m->state.heat;
		return true;
	}

	UInt32 Piloted() { return s_hullID; }

	//hull health is the envelope's fabric, the engine demand poll skips vtol craft
	static float Integrity(UInt32 hullID)
	{
		TESForm* form = hullID ? LookupForm(hullID) : nullptr;
		if (!form || !form->GetIsReference()) return 1.0f;
		float base = VehicleBaseHealth((TESObjectREFR*)form);
		float current = VehicleCurrentHealth((TESObjectREFR*)form);
		return base > 0 && std::isfinite(current) ? BalloonDynamics::Clamp(current / base, 0, 1) : 1.0f;
	}

	void Command(VehicleSessionState& bank, const FlightPlanner::Snapshot& snap, FlightPlanner::Command& cmd, float dt)
	{
		if (!IsBalloon(bank.cfg) || !std::isfinite(dt) || dt <= 0 || cmd.mode == FlightPlanner::kStartOverlap
			|| cmd.mode == FlightPlanner::kAwaitingBody) return;
		const BalloonDynamics::Params& p = bank.cfg.balloonParams;
		unsigned passengers = SeatOccupancy::Count(bank.vehRefID);
		Memory& m = Remember(bank.vehRefID, p, passengers);
		const FlightPlanner::State& st = bank.flight;
		bool supported = st.supportEverSeen && st.supportContactValid && std::isfinite(st.supportGap);
		bool pilot = &bank == &s_playerSession && s_hullID == bank.vehRefID;
		BalloonDynamics::Input in;
		in.dt = dt;
		in.vent = pilot && s_ventWanted;
		in.passengers = passengers;
		in.integrity = Integrity(bank.vehRefID);
		in.gap = supported ? st.supportGap : 0;
		in.gapValid = supported;
		in.measuredX = snap.velocity.x;
		in.measuredY = snap.velocity.y;
		in.measuredZ = snap.velocity.z;
		//the drive sim's request carries the last command, wind and all, so it is never the trim
		if (pilot) {
			in.trimX = s_forwardX * s_creep * p.creep;
			in.trimY = s_forwardY * s_creep * p.creep;
		}
		Wind(p, in.windX, in.windY);
		float accel = BalloonDynamics::Acceleration(p, m.state, passengers, in.integrity, m.state.gap);
		//a descent the shell refuses is the ground or a roof under the basket
		if (accel <= 0 && m.state.vz < -0.2f && std::fabs(snap.velocity.z) < 0.3f) s_resting += dt;
		else if (accel > 0 || std::fabs(snap.velocity.z) > 0.6f) s_resting = 0;
		in.grounded = (supported && st.supportGap < kGroundedGap) || s_resting > 0.25f;
		bool fuelled = pilot && snap.powered && s_fuel > 0;
		m.assisting = fuelled && !s_burnerWanted && !s_ventWanted && !in.grounded
			&& BalloonDynamics::AssistBurn(p, m.state, passengers, in.integrity, m.assisting);
		in.burner = fuelled && (s_burnerWanted || m.assisting);
		bool wasGrounded = m.swing.grounded;
		BalloonDynamics::Step(m.state, p, in);
		BalloonSwing::Input swing;
		swing.dt = dt;
		swing.vx = m.state.vx;
		swing.vy = m.state.vy;
		swing.vz = snap.velocity.z;
		swing.climb = m.state.vz;
		swing.burner = m.state.burner;
		swing.grounded = in.grounded;
		m.aloft = in.grounded ? 0 : BalloonDynamics::Clamp((m.state.gap - kGroundedGap) / kAloftSpan, 0, 1);
		swing.aloft = m.aloft;
		float windShare = p.windHeight > 0 ? BalloonDynamics::Clamp(m.state.gap / p.windHeight, 0, 1) : 1.0f;
		windShare = windShare * windShare * (3.0f - 2.0f * windShare);
		swing.wind = p.windDrift > 0 ? std::sqrt(in.windX * in.windX + in.windY * in.windY) / p.windDrift * windShare : 0;
		m.airX = in.windX * windShare - m.state.vx;
		m.airY = in.windY * windShare - m.state.vy;
		m.airZ = -snap.velocity.z;
		float envelope = WindShare(p, m.state.gap + kEnvelopeHeight);
		m.windX = in.windX * envelope;
		m.windY = in.windY * envelope;
		BalloonSwing::Step(m.swing, p, swing);
		if (pilot && in.grounded && !wasGrounded) {
			s_touchdown.pending = true;
			s_touchdown.sink = snap.velocity.z < 0 ? -snap.velocity.z : 0;
			s_touchdown.drift = std::sqrt(m.state.vx * m.state.vx + m.state.vy * m.state.vy);
		}
		//the havok broadphase border freezes any body that crosses it, world aabb max z at +0x328
		UInt8* world = (UInt8*)snap.tokens.world;
		float top = world ? *(float*)(world + 0x328) * 7.0f : 0;
		if (world && std::isfinite(top) && snap.position.z > top - 400.0f && m.state.vz > 0) m.state.vz = 0;
		cmd.linearVelocity = {m.state.vx, m.state.vy, m.state.vz + BalloonDynamics::kGravity * dt};
		cmd.verticalAccel = accel;
		bank.hoverVertCmd = m.state.vz;
		if (!pilot) return;
		s_grounded = in.grounded;
		s_view.valid = true;
		s_view.heightValid = supported;
		s_view.height = m.state.gap / 70.0f;
		s_view.climb = snap.velocity.z;
		s_view.heat = m.state.heat;
		s_view.floatHeat = BalloonDynamics::FloatHeat(p, passengers);
		s_view.burner = m.state.burner;
		s_view.vent = m.state.vent;
		s_view.integrity = in.integrity;
		s_logWait -= dt;
		if (s_logWait <= 0) {
			s_logWait = 1.0f;
			Log("balloon: %08X heat %.1f/%.1f burner %.2f vent %.2f vz %.2f/%.2f v %.2f/%.2f wind %.2f/%.2f gap %.0f%s grounded %u rest %.2f fuel %.1f hp %.2f aboard %u mode %u",
				bank.vehRefID, m.state.heat, s_view.floatHeat, m.state.burner, m.state.vent, m.state.vz, snap.velocity.z,
				m.state.vx, m.state.vy, in.windX, in.windY, m.state.gap, supported ? "" : "?", in.grounded ? 1u : 0u,
				s_resting, s_fuel, in.integrity, passengers, (UInt32)cmd.mode);
		}
	}

	bool Coast(UInt32 hullID, const Config& config, bool airborne, float dt, float& vx, float& vy, float& vz)
	{
		Memory* m = IsBalloon(config) ? Recall(hullID) : nullptr;
		if (!m || !std::isfinite(dt) || dt <= 0) return false;
		m->swing = BalloonSwing::State();
		m->assisting = false;
		BalloonDynamics::Input in;
		in.dt = dt;
		in.integrity = Integrity(hullID);
		in.grounded = !airborne;
		in.measuredX = vx;
		in.measuredY = vy;
		in.measuredZ = vz;
		Wind(config.balloonParams, in.windX, in.windY);
		BalloonDynamics::Step(m->state, config.balloonParams, in);
		vx = m->state.vx;
		vy = m->state.vy;
		vz = m->state.vz;
		return true;
	}

	bool Pose(UInt32 hullID, float heading, BalloonSwing::Pose& pose)
	{
		const Memory* m = Recall(hullID);
		if (!m || !std::isfinite(heading)) return false;
		pose = BalloonSwing::ModelPose(m->swing, heading, m->aloft);
		return true;
	}

	static NiAVObject* Find(NiNode* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}

	static void Scale(NiNode* root, const char* name, float scale)
	{
		NiAVObject* node = Find(root, name);
		if (!node || node->m_transformLocal.scale == scale) return;
		node->m_transformLocal.scale = scale;
		NiUpdateData update;
		node->UpdateDownwardPass(update, 0);
	}

	static void Vent(NiNode* root, float open)
	{
		NiAVObject* vent = Find(root, "##CrownVent");
		if (!vent) return;
		if (root != s_ventRoot) {
			s_ventRoot = root;
			s_ventBase = vent->m_transformLocal.translate.z;
		}
		float z = s_ventBase + open * kVentLift;
		if (vent->m_transformLocal.translate.z == z) return;
		vent->m_transformLocal.translate.z = z;
		NiUpdateData update;
		vent->UpdateDownwardPass(update, 0);
	}

	static void HideLight()
	{
		if (!s_light) return;
		s_light->Hide();
		if (s_lightVisible) {
			ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
			if (scene)
				if (LightingData* data = scene->FindPointLight(s_light)) scene->UpdateQueuedLight(data);
		}
		s_lightVisible = false;
	}

	//one process-owned light reused across rides, the saucer's pattern
	static bool Pool()
	{
		if (s_light) return true;
		s_light = NiPointLight::Create();
		if (!s_light) return false;
		InterlockedIncrement(&s_light->m_uiRefCount);
		s_light->m_flags |= NiAVObject::kNiFlag_DisplayObject | NiAVObject::kNiFlag_IsPointLight
			| NiAVObject::kNiFlag_DoneInitLights;
		s_light->Hide();
		s_light->ambientColor = {0, 0, 0};
		s_light->diffuseColor = {1.0f, 0.62f, 0.26f};
		s_light->fadeValue = 2;
		s_light->radius = 600;
		s_light->radius0E4 = 1;
		s_light->baseLight = nullptr;
		s_light->obj0EC = nullptr;
		s_light->resetTraits = false;
		s_light->extraFlags = 0;
		return true;
	}

	static void Light(const NiVector3& at, float brightness, float dt)
	{
		if (brightness < 0.05f) {
			HideLight();
			return;
		}
		if (!Pool()) return;
		s_light->LocalTranslate() = at;
		s_light->WorldTranslate() = at;
		s_light->radius = 500.0f + 900.0f * brightness;
		s_light->fadeValue = 0.8f + 2.2f * brightness;
		s_light->Show();
		if (!s_lightVisible) s_lightTimer = 0;
		s_lightVisible = true;
		s_lightTimer -= dt;
		s_queueGrace -= dt;
		if (s_lightTimer > 0) return;
		s_lightTimer = 0.1f;
		ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
		if (!scene) return;
		if (s_sceneIdentity != (UInt32)scene) {
			s_sceneIdentity = (UInt32)scene;
			s_queued = false;
		}
		LightingData* data = scene->FindPointLight(s_light);
		if (data) {
			s_queued = true;
			scene->UpdateQueuedLight(data);
		} else if (!s_queued || s_queueGrace <= 0) {
			s_queued = scene->QueuePointLight(s_light, true) != nullptr;
			s_queueGrace = 1;
		}
	}

	//the basket meets the ground: its weight in the wicker, dust from under its corners
	static void Touch(TESObjectREFR* hull, NiNode* root, const Touchdown& touch)
	{
		float hit = touch.sink + touch.drift * 0.4f;
		if (hit < kTouchQuiet) return;
		PlayAttachedVehicleSound(hit > kTouchHard ? kLandings : kBumps,
			BalloonDynamics::Clamp(0.35f + hit / kTouchHard * 0.4f, 0.35f, 1.0f));
		Log("balloon: touchdown %08X sink %.2f drift %.2f", hull->refID, touch.sink, touch.drift);
		if (!s_dustTried) {
			s_dustTried = true;
			ModelLoader* loader = ModelLoader::GetSingleton();
			s_dustReady = loader && loader->LoadModel(kDust, 0, true, false, false) != nullptr;
		}
		if (!s_dustReady || !hull->parentCell || hit < kTouchDust) return;
		const NiMatrix33& r = root->m_transformWorld.rotate;
		const NiVector3& o = root->m_transformWorld.translate;
		float scale = BalloonDynamics::Clamp(hit / kTouchHard, 0.6f, 1.6f) * 2.0f;
		for (float fx : {-kBasketHalf, kBasketHalf})
			for (float fy : {-kBasketHalf, kBasketHalf}) {
				TempParticle::Point at = {o.x + r.cr[0][0] * fx + r.cr[0][1] * fy, o.y + r.cr[1][0] * fx + r.cr[1][1] * fy, o.z + 4.0f};
				TempParticle::Matrix up = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
				TempParticle::Spawn(hull->parentCell, kDust, up, at, 1.2f, scale);
			}
	}

	//the burner draws on the balloon's own tanks, the pilot light's trickle is the engine's
	static float BurnFuel(UInt32 hull, const Config& config, float burner, float dt)
	{
		VehPersist& tank = Persist(hull, config);
		tank.fuel -= burner * config.balloonParams.fuelPerSecond * s_cfgGlobal.fuelUse * 0.01f * dt;
		if (!(tank.fuel > 0)) tank.fuel = 0;
		return tank.fuel;
	}

	static void Sounds(float burner, float vent, float dt)
	{
		bool audible = burner > 0.03f;
		if (audible && s_burnerSound.soundKey == 0xFFFFFFFF) StartLoopFile(&s_burnerSound, kBurnerLoop, 0);
		if (s_burnerSound.soundKey != 0xFFFFFFFF) {
			if (audible) {
				SetLoopVolDb(s_burnerSound, -14.0f + 14.0f * burner);
				SetLoopPitchPct(s_burnerSound, 94.0f + 6.0f * burner);
			} else StopLoopHandle(s_burnerSound);
		}
		bool venting = vent > 0.05f;
		if (venting && s_ventSound.soundKey == 0xFFFFFFFF) StartLoopFile(&s_ventSound, kVentLoop, 0);
		if (s_ventSound.soundKey != 0xFFFFFFFF) {
			if (venting) SetLoopVolDb(s_ventSound, -20.0f + 16.0f * vent);
			else StopLoopHandle(s_ventSound);
		}
		s_creakWait -= dt;
		if (s_creakWait <= 0) {
			s_creakWait = 5.0f + (float)(rand() % 70) * 0.1f;
			if (!s_grounded) PlayAttachedVehicleSound(kCreaks, 0.45f);
		}
	}

	static void Messages(float integrity, bool running, float dt)
	{
		s_messageWait -= dt;
		UInt8 stage = integrity <= 0.25f ? 2 : integrity <= 0.6f ? 1
																 : 0;
		if (stage > s_damageStage) {
			CornerMessage(stage == 2 ? "The envelope is torn open." : "The envelope is holed and losing heat.");
			s_damageStage = stage;
		} else if (stage < s_damageStage) s_damageStage = stage;
		if (!s_burnerWanted || s_burnerHeld || s_messageWait > 0) return;
		if (!running) {
			CornerMessage("The pilot light is out.");
			s_messageWait = 4.0f;
		} else if (s_fuel <= 0) {
			CornerMessage("The burner tanks are empty. Refuel them with Flamer Fuel.");
			PlayAttachedVehicleSound(kNoFuel, 0.6f);
			s_messageWait = 4.0f;
		}
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		BalloonIdle::Update(dt);
		const VehicleSessionState& session = s_playerSession;
		if (!session.driving || !IsBalloon(session.cfg)) {
			if (s_hullID) Release();
			return;
		}
		TESForm* form = LookupForm(session.vehRefID);
		TESObjectREFR* hull = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		NiNode* root = hull && hull->parentCell ? hull->GetRefNiNode() : nullptr;
		if (!root || !pc) return;
		if (s_hullID != hull->refID) {
			Release();
			s_hullID = hull->refID;
			BalloonIdle::Take(s_hullID, s_canvas);
			s_damageStage = 0;
			s_view = View();
		}
		bool control = !session.aiDriving && !session.transition.phase && !ConfigMenu::IsOpen() && !ConsoleIsOpen();
		bool wanted = control && RideControls::Held(RideControls::Action::Jump);
		s_ventWanted = control && RideControls::Held(RideControls::Action::Crouch);
		s_creep = control ? (RideControls::Held(RideControls::Action::MoveForward) ? 1.0f : 0) - (RideControls::Held(RideControls::Action::MoveBack) ? 1.0f : 0) : 0;
		//the model's x axis is the basket's forward
		const NiMatrix33& facing = root->m_transformWorld.rotate;
		float fx = facing.cr[0][0], fy = facing.cr[1][0], flat = std::hypot(fx, fy);
		if (flat > 0.1f) {
			s_forwardX = fx / flat;
			s_forwardY = fy / flat;
		}
		bool running = session.engineDemand.running;
		s_fuel = session.cfg.fuelOn ? Persist(hull->refID, session.cfg).fuel : 0;
		Memory* m = Recall(hull->refID);
		bool lit = (wanted || (m && m->assisting)) && running && s_fuel > 0;
		if (lit && !s_burnerHeld) PlayAttachedVehicleSound(kBurnerStart, 0.9f);
		float burner = m ? m->state.burner : 0;
		float vent = m ? m->state.vent : 0;
		if (!lit && s_burnerHeld && burner > 0.3f) PlayAttachedVehicleSound(kBurnerStop, 0.7f);
		s_burnerWanted = wanted;
		Messages(s_view.valid ? s_view.integrity : 1.0f, running, dt);
		s_burnerHeld = lit;
		s_time += dt;
		float flicker = 0.84f + 0.1f * std::sin(s_time * 23.0f) * std::sin(s_time * 7.3f) + 0.06f * std::sin(s_time * 41.0f);
		Scale(root, "##BurnerFlame", burner < 0.02f ? kHidden : burner * flicker);
		Scale(root, "##PilotFlame", running ? 0.9f + 0.1f * std::sin(s_time * 17.0f) : kHidden);
		Vent(root, vent);
		NiAVObject* nozzle = Find(root, "BalloonBurnerAnchor");
		if (nozzle) {
			NiVector3 at = nozzle->WorldTranslate();
			at.z += 140.0f;
			Light(at, burner * flicker, dt);
		}
		if (m) {
			BalloonCanvas::Inputs canvas;
			canvas.heat = m->state.heat;
			canvas.floatHeat = s_view.valid ? s_view.floatHeat : session.cfg.balloonParams.floatHeat;
			canvas.maxHeat = session.cfg.balloonParams.maxHeat;
			canvas.burner = burner;
			canvas.vent = vent;
			canvas.breathe = session.cfg.balloonParams.breathe;
			canvas.airX = m->airX;
			canvas.airY = m->airY;
			canvas.airZ = m->airZ;
			canvas.windX = m->windX;
			canvas.windY = m->windY;
			canvas.anchored = 1.0f - m->aloft;
			canvas.swingX = m->swing.sx * m->aloft;
			canvas.swingY = m->swing.sy * m->aloft;
			canvas.spin = session.cfg.balloonParams.spin;
			BalloonCanvas::Update(s_canvas, root, canvas, dt);
		}
		if (!s_grounded && !s_flight.aloft) {
			s_flight.aloft = true;
			s_flight.seconds = 0;
			s_flight.start = hull->position;
		}
		if (s_flight.aloft) s_flight.seconds += dt;
		bool landed = false;
		Touchdown touch;
		if (s_touchdown.pending) {
			s_touchdown.pending = false;
			touch = s_touchdown;
			s_lastSink = touch.sink;
			Touch(hull, root, touch);
			landed = s_flight.aloft;
		}
		float travelled = landed ? std::hypot(hull->position.x - s_flight.start.x, hull->position.y - s_flight.start.y) / 70.0f : 0;
		if (session.cfg.fuelOn) s_fuel = BurnFuel(hull->refID, session.cfg, burner, dt);
		s_view.fuel = s_fuel;
		s_view.fuelCap = session.cfg.fuelCap;
		Sounds(burner, vent, dt);
		if (landed) {
			s_flight.aloft = false;
			//a records card is ui work, it waits for the scene and the inventory to be done
			Records::BalloonLanded(s_flight.seconds, travelled, touch.sink);
		}
	}

	bool Basket(bool& grounded, float& sink)
	{
		grounded = s_grounded;
		sink = s_lastSink;
		return s_hullID && s_view.valid;
	}

	bool GaugeVisible()
	{
		return s_hullID && s_view.valid && s_playerSession.driving && IsBalloon(s_playerSession.cfg)
			&& !s_playerSession.transition.phase;
	}

	void DrawGauge(ImDrawList* draw, const ImVec2& display)
	{
		using namespace NativeUI;
		if (!draw || !GaugeVisible()) return;
		BeginFrame(1, Pointer(), false);
		SetLive(false);
		Canvas canvas;
		canvas.scale = display.y / 960.0f;
		float right = display.x / canvas.scale - 40;
		float x = right - 230, y = 330;
		Frame(draw, canvas, x, y, 230, 196, 0.75f);
		char line[64];
		float row = y + 12;
		auto put = [&](const char* label, const char* value, float alpha) {
			Text(draw, canvas, GameFonts::kLarge, x + 14, row, 17, Hud(0.6f * alpha), label);
			Text(draw, canvas, GameFonts::kLarge, right - 14, row, 19, Hud(alpha), value, Align::Right);
			row += 30;
		};
		if (s_view.heightValid) sprintf_s(line, "%.0f m", s_view.height);
		else strcpy_s(line, "HIGH");
		put("ALTITUDE", line, 1);
		sprintf_s(line, "%+.1f m/s", s_view.climb);
		put("CLIMB", line, 1);
		sprintf_s(line, "%.0f C", kAmbientC + s_view.heat);
		put("ENVELOPE", line, s_view.heat > s_view.floatHeat ? 1.0f : 0.75f);
		sprintf_s(line, "%.0f / %.0f", s_view.fuel, s_view.fuelCap);
		put("FLAMER FUEL", line, s_view.fuel > 0 ? 1.0f : 0.5f);
		sprintf_s(line, "%.0f%%", s_view.integrity * 100.0f);
		put("FABRIC", line, s_view.integrity > 0.6f ? 0.75f : 1.0f);
		const char* state = s_view.burner > 0.1f ? "BURNER" : s_view.vent > 0.1f ? "VENT OPEN"
			: s_playerSession.engineDemand.running                               ? "PILOT LIT"
																				 : "PILOT OUT";
		Text(draw, canvas, GameFonts::kGlowLarge, x + 115, row - 2, 19, Hud(s_view.burner > 0.1f ? 1.0f : 0.6f), state, Align::Centre);
	}

	void Release()
	{
		TESForm* form = s_hullID ? LookupForm(s_hullID) : nullptr;
		if (form && form->GetIsReference())
			if (NiNode* root = ((TESObjectREFR*)form)->GetRefNiNode()) {
				Scale(root, "##BurnerFlame", kHidden);
				Scale(root, "##PilotFlame", kHidden);
				Vent(root, 0);
				if (!BalloonIdle::Adopt(s_hullID, s_canvas)) BalloonCanvas::Release(s_canvas, root);
			}
		s_canvas = BalloonCanvas::State();
		HideLight();
		StopLoopHandle(s_burnerSound);
		StopLoopHandle(s_ventSound);
		s_hullID = 0;
		s_burnerWanted = s_ventWanted = s_burnerHeld = false;
		s_creep = 0;
		s_resting = 0;
		s_grounded = true;
		s_touchdown = Touchdown();
		s_flight = FlightLog();
		s_lastSink = 0;
		s_view = View();
	}

	void Reset()
	{
		HideLight();
		s_canvas = BalloonCanvas::State();
		BalloonIdle::Reset();
		s_burnerSound = Sound();
		s_ventSound = Sound();
		for (Memory& m : s_memory) m = Memory();
		s_memoryCursor = 0;
		s_hullID = 0;
		s_burnerWanted = s_ventWanted = s_burnerHeld = false;
		s_creep = 0;
		s_ventRoot = nullptr;
		s_sceneIdentity = 0;
		s_queued = false;
		s_resting = s_lightTimer = s_queueGrace = 0;
		s_grounded = true;
		s_touchdown = Touchdown();
		s_flight = FlightLog();
		s_lastSink = 0;
		s_view = View();
	}
}
