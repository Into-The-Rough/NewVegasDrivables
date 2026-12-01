#include "nvse/GameObjects.h"
#include "nvse/GameTiles.h"
#include "DashboardRuntime.h"
#include "DashboardAccess.h"
#include "DashboardPolicy.h"
#include "AircraftDashboard.h"
#include "Config.h"
#include "RoadInstruments.h"
#include "DrivingHeadingStrip.h"
#include "Plane.h"
#include "VertibirdHUDPolicy.h"
#include "VertibirdTelemetry.h"
#include "Rotorcraft.h"
#include "OneBody.h"
#include "ThermalView.h"
#include "MissileCamera.h"
#include "ShipWeapons.h"
#include "DrivingWeapons.h"
#include "NuclearRack.h"
#include "FixedWingGunSight.h"
#include "TankFlamer.h"
#include "../dynamics/FlightPlanner.h"
#include <algorithm>
#include <cmath>

namespace Drivables
{
	float Approach(float current, float target, float rate, float dt);
}

namespace Drivables::DashboardRuntime
{
	//uio injects the drivables dashboard under HUDMainMenu
	//dial geometry mirrors tools/build_dashboard.py, in clockwise degrees from twelve o'clock
	constexpr float kDialD0 = 240.0f, kDialD1 = 480.0f;
	constexpr float kDialRpm = 8000.0f;
	constexpr float kFuelD0 = 225.0f, kFuelSweep = 90.0f;
	constexpr float kCondD0 = 135.0f, kCondSweep = -90.0f;
	constexpr float kLampFuelPct = 0.15f, kLampEngPct = 0.30f;

	enum
	{
		kLamp_Fuel = 1,
		kLamp_Eng = 2,
		kLamp_Boost = 4,
		kLamp_BoostSpent = 8,
	};

	static float s_hudSpeedAng = kDialD0;
	static float s_hudHoloFill = 0;
	static float s_hudRpmAng = kDialD0;
	static float s_hudFuelAng = kFuelD0;
	static float s_hudCondAng = kCondD0 + kCondSweep;
	static int s_hudGearState = -1;
	static int s_hudSpeedValue = -1;
	static int s_hudLamps = -1;
	static int s_hudReticle = -1;
	static int s_hudTankPane = -1;
	static int s_hudTankMsl = -99;
	static float s_hudTankFill = -1;
	static int s_hudFlameMode = -1, s_hudFlameHeat = -1;
	static int s_hudBootAlpha = -1;
	static DashboardPolicy::BootState s_dashboardBoot;
	static bool s_hudShown = false, s_hudLogged = false;

	static float s_hudFlightT = 0;
	static bool s_hudFlightOn = false;
	static int s_hudAltCache = -1, s_hudSpdCache = -1, s_hudHdgCache = -1;
	static int s_hudMslLamp = -1;
	static char s_flightPaneText[7][80] = {};
	static int s_flightTtiTenths = -2;
	static int s_hudPayload = -1;
	static const char* s_mslCue = nullptr;
	static float s_mslCueTimer = 0;

	namespace PlaneDashboard
	{
		static AircraftDashboard::Cache<PlaneHUD::View> cache;
		void Reset() { cache.Reset(); }
		void Hide(UInt8* root) { cache.Hide(root,"vehPlaneHUD"); }
		void Update(UInt8* root,TESObjectREFR* vehicle,float dt, const Frame& frame)
		{
			if(!vehicle)return;
			if(std::isfinite(dt)&&dt>0)s_mslCueTimer=(std::max)(0.0f,s_mslCueTimer-dt);
			Tile* panel=cache.Poll(root,vehicle->refID,dt,"vehPlaneHUD");
			if(!panel)return;
			float fuel=frame.config.fuelOn&&frame.config.fuelCap>0?DashboardAccess::Fuel(vehicle->refID, frame.config)/frame.config.fuelCap:1;
			float hull=DashboardAccess::HealthPercent(vehicle)*.01f;
			PlaneHUD::Telemetry telemetry=Plane::ReadHUD(vehicle->refID);
			AircraftHUD::Stores stores;
			stores.fitted=DrivingWeapons::PayloadFitted(frame.config);
			if(stores.fitted) {
				stores.payload=DrivingWeapons::Payload(frame.config);
				stores.capacity = NuclearRack::Capacity(frame.config);
				stores.count = stores.capacity ? NuclearRack::Count(vehicle->refID, frame.config)
					: DrivingWeapons::PayloadStores(stores.payload,PlayerCharacter::GetSingleton());
				stores.cooldown=frame.missileCooldown;
				stores.refusal=s_mslCueTimer>0?s_mslCue:"";
				stores.low=telemetry.valid&&VertibirdHardpoints::ReleaseTooLow(stores.payload,telemetry.height,frame.config.nukeMinHeight);
				if (stores.capacity) {
					stores.low = !std::isfinite(telemetry.height) || telemetry.height < frame.config.nukeMinHeight;
					if (s_mslCueTimer <= 0) {
						if (NuclearRack::Parked(telemetry)) stores.refusal = stores.count < (int)stores.capacity ? "RELOAD" : "FULL";
						else if (!telemetry.valid || telemetry.grounded) stores.refusal = "PARK";
						else if (DrivingWeapons::Stowed()) stores.refusal = "STOWED";
					}
				}
			}
			auto view=PlaneHUD::Present(telemetry,fuel,hull,frame.config.fuelOn!=0,stores);
			if (!stores.fitted && frame.config.weaponLow)
				std::snprintf(view.text[PlaneHUD::kPayload],80,"CANNON / %s",
					DrivingWeapons::Stowed()?"STOWED":"ARMED");
			static const char* const texts[]={"planeMode","planeTarget","planeUnits","planeClimb","planeGear",
				"planePower","planeFuel","planeHull","planeCue","planePayload"};
			static const char* const values[]={"_bank","_horizonX","_horizonY","_horizonWidth","_power","_fuel","_hull",
				"_cruise","_gearDown","_gearMoving","_cueR","_cueG","_cueB",
				"_engine0","_engine1","_engine2","_engine3","_engineCount","_valid"};
			cache.Draw(panel,view,texts,values,"plane");
		}
	}

	namespace VertibirdDashboard
	{
		static AircraftDashboard::Cache<VertibirdHUD::View> cache;
		void Reset() { cache.Reset(); }
		void Hide(UInt8* root) { cache.Hide(root,"vehVertibirdHUD"); }
		void Update(UInt8* root,TESObjectREFR* vehicle,float dt, const Frame& frame)
		{
			if(!vehicle)return;
			if(std::isfinite(dt)&&dt>0)s_mslCueTimer=(std::max)(0.0f,s_mslCueTimer-dt);
			Tile* panel=cache.Poll(root,vehicle->refID,dt,"vehVertibirdHUD");
			if(!panel)return;
			const auto& flight=frame.flight;
			const auto& snap=flight.snap;
			auto t=VertibirdTelemetry::Read(flight,vehicle->refID,frame.flightAuthority,frame.flightCommandValid);
			t.engine=frame.engineOn;t.starting=frame.starting;
			t.rotor=Rotorcraft::Get(vehicle->refID).speed;
			t.hold=frame.config.ascendHold&&flight.holdValid&&t.engine&&snap.verticalCommand==0
				&&flight.landing==FlightPlanner::kLandingNone
				&&flight.mode!=FlightPlanner::kUnpoweredCoast&&flight.mode!=FlightPlanner::kParking;
			t.holdHeight=flight.holdZ/70;
			t.blocked=flight.mode==FlightPlanner::kHardBlocked||flight.mode==FlightPlanner::kTrafficBrake
				||flight.mode==FlightPlanner::kStartOverlap;
			t.site=flight.landingSite.status;
			OneBody::GearStatus gear;
			t.gearKnown=OneBody::ReadGearStatus(vehicle->refID,gear)&&gear.available;
			t.gearDown=gear.down;t.gearMoving=gear.moving;t.gearMode=gear.mode;
			float rest=OneBody::GearMinimumGap(vehicle->refID);
			t.grounded=flight.landing==FlightPlanner::kLandingRest
				||(t.gearKnown&&gear.down&&!gear.moving&&t.site==LandingFootprint::kSafe
					&&flight.landingSite.gap<=rest+3&&std::fabs(t.climb)<.3f&&std::hypot(t.vx,t.vy)<1);
			if(t.grounded)t.hold=false;
			t.fuelOn=frame.config.fuelOn!=0;
			t.fuel=t.fuelOn&&frame.config.fuelCap>0?DashboardAccess::Fuel(vehicle->refID, frame.config)/frame.config.fuelCap:1;
			t.hull=DashboardAccess::HealthPercent(vehicle)*.01f;
			t.payload=VertibirdHardpoints::Stores(frame.config.vertibirdPayload);
			t.payloadFitted=frame.config.missileLow!=0;t.cooldown=frame.missileCooldown;
			t.hardpoints=frame.config.missileLow||frame.config.nukeBay;t.thermalSight=frame.config.thermalSight!=0;
			t.stores=DrivingWeapons::PayloadStores(t.payload,PlayerCharacter::GetSingleton());
			t.releaseMin=frame.config.nukeMinHeight;
			t.locked=ThermalView::LockTargetID()!=0;t.thermal=ThermalView::ModeLabel();
			t.missileCamera=MissileCamera::Active();
			t.refusal=s_mslCueTimer>0?s_mslCue:"";
			ShipWeapons::FlightTelemetry missile;
			if(ShipWeapons::Telemetry(vehicle->refID,missile)&&missile.active&&missile.estimateValid)
				t.impactSeconds=missile.estimatedSeconds;
			auto view=VertibirdHUD::Present(t);
			static const char* const texts[]={"birdMode","birdTarget","birdStatus","birdClimb","birdGear","birdGearMode",
				"birdRotor","birdFuel","birdHull","birdPayload","birdImpact","birdThermal","birdCue"};
			static const char* const values[]={"_driftX","_driftY","_rotor","_fuel","_hull","_hold","_gearDown",
				"_gearMoving","_cueR","_cueG","_cueB","_valid"};
			cache.Draw(panel,view,texts,values,"bird");
		}
	}

	void Reset()
	{
		RoadInstruments::Reset();
		DrivingHeadingStrip::Reset();
		PlaneDashboard::Reset();
		VertibirdDashboard::Reset();
		memset(s_flightPaneText, 0, sizeof(s_flightPaneText));
		s_hudSpeedAng = kDialD0;
		s_hudRpmAng = kDialD0;
		s_hudFuelAng = kFuelD0;
		s_hudCondAng = kCondD0 + kCondSweep;
		s_hudGearState = -1;
		s_hudSpeedValue = -1;
		s_hudLamps = -1;
		s_hudBootAlpha = -1;
		s_hudTankPane = -1;
		s_hudTankMsl = -99;
		s_hudTankFill = -1;
		s_hudFlameMode = s_hudFlameHeat = -1;
		s_dashboardBoot = DashboardPolicy::BootState();
	}

	void Hide()
	{
		DrivingHeadingStrip::Hide();
		if (!s_hudShown) return;
		UInt8* root = HudRootTile();
		if (!root) return;	//leave the flag set so a later call retries the hide
		s_hudShown = false;
		PlaneDashboard::Hide(root);
		FixedWingGunSight::Hide();
		VertibirdDashboard::Hide(root);
		s_hudLamps = -1;
		s_hudReticle = -1;
		s_hudTankPane = -1;
		s_hudTankMsl = -99;
		s_hudTankFill = -1;
		s_hudFlameMode = s_hudFlameHeat = -1;
		//needles follow the cluster's visible, lamps carry their own so they need clearing here
		TileFloat(HudTileChild(root, "vehCluster"), "visible", 0);
		TileFloat(HudTileChild(root, "vehTankRose"), "visible", 0);
		TileFloat(HudTileChild(root, "vehTankMslLamp"), "visible", 0);
		TileFloat(HudTileChild(root, "vehTankMslSpent"), "visible", 0);
		TileFloat(HudTileChild(root, "vehTankFlame"), "visible", 0);
		TileFloat(HudTileChild(root, "vehHoloFrame"), "visible", 0);
		TileFloat(HudTileChild(root, "vehHoloBoost"), "visible", 0);
		TileFloat(HudTileChild(root, "vehLampFuel"), "visible", 0);
		TileFloat(HudTileChild(root, "vehLampEng"), "visible", 0);
		TileFloat(HudTileChild(root, "vehLampBoost"), "visible", 0);
		TileFloat(HudTileChild(root, "vehLampBoostSpent"), "visible", 0);
		TileFloat(HudTileChild(root, "vehReticle"), "visible", 0);
		TileFloat(HudTileChild(root, "vehAmmo"), "visible", 0);
		TileFloat(HudTileChild(root, "vehHoloFlight"), "visible", 0);
		s_hudFlightOn = false;
		s_hudMslLamp = -1;
		s_hudAltCache = s_hudSpdCache = s_hudHdgCache = -1;
	}

	static void FlightPaneText(UInt8* root, unsigned slot, const char* name, const char* value)
	{
		if (!strcmp(s_flightPaneText[slot], value)) return;
		UInt8* tile = HudTileChild(root, name);
		if (!tile) return;
		TileString(tile, "string", value);
		strncpy_s(s_flightPaneText[slot], value, _TRUNCATE);
	}

	static void UpdateMissileTimeHud(UInt8* root, const Frame& frame)
	{
		if (!IsVtolAircraft(frame.config)) return;
		ShipWeapons::FlightTelemetry missile;
		int tenths = -1;
		if (ShipWeapons::Telemetry(frame.vehicleID, missile) && missile.active
			&& missile.estimateValid && std::isfinite(missile.estimatedSeconds))
			tenths = (int)std::ceil((std::max)(0.0f,
				(std::min)(99.9f, missile.estimatedSeconds)) * 10.0f);
		if (tenths == s_flightTtiTenths) return;
		s_flightTtiTenths = tenths;
		char value[16];
		if (tenths < 0) strcpy_s(value, "---");
		else sprintf_s(value, "~%d.%ds", tenths / 10, tenths % 10);
		FlightPaneText(root, 3, "vehFlightTtiVal", value);
	}

	static void UpdateFlightAssistHud(UInt8* root, float altitude, const Frame& frame)
	{
		if (!IsVtolAircraft(frame.config)) return;
		OneBody::GearStatus gear;
		bool gearKnown = OneBody::ReadGearStatus(frame.vehicleID, gear) && gear.available;
		FlightPaneText(root, 0, "vehFlightGearVal", !gearKnown ? "---"
			: gear.moving ? "TRANSIT" : gear.down ? "DOWN" : "UP");
		FlightPaneText(root, 1, "vehFlightModeVal", !gearKnown ? "---"
			: gear.mode == VertibirdGear::kAuto ? "AUTO"
			: gear.mode == VertibirdGear::kDown ? "DOWN" : "UP");
		const FlightPlanner::State& flight = frame.flight;
		bool velocityKnown = frame.flightAuthority && frame.flightCommandValid
			&& flight.admitted && std::isfinite(flight.snap.velocity.z);
		char value[32];
		if (velocityKnown) sprintf_s(value, "%+.1f", flight.snap.velocity.z);
		else strcpy_s(value, "---");
		FlightPaneText(root, 2, "vehFlightVsVal", value);
		const char* warning = "";
		bool approach = velocityKnown && altitude >= 0 && altitude < 20.0f
			&& flight.snap.velocity.z < 0.5f;
		if (approach) {
			if (flight.snap.velocity.z < -3.0f) warning = "SINK RATE";
			else if (!gearKnown) warning = "GEAR UNKNOWN";
			else if (!gear.down && !gear.moving) warning = "GEAR UP";
			else switch (flight.landingSite.status) {
			case LandingFootprint::kEdge: warning = "LANDING EDGE"; break;
			case LandingFootprint::kSlope: warning = "SLOPE TOO STEEP"; break;
			case LandingFootprint::kUneven: warning = "UNEVEN GROUND"; break;
			case LandingFootprint::kObstructed: warning = "LANDING OBSTRUCTED"; break;
			case LandingFootprint::kUnknown: warning = "GROUND UNKNOWN"; break;
			default: break;
			}
		}
		if (!*warning) {
			if (MissileCamera::Active()) warning = "MISSILE CAM";
		}
		FlightPaneText(root, 4, "vehFlightWarning", warning);
	}

	static void ApplyClusterStyle(UInt8* root, const char* style, UInt32 speedUnits, bool fuel, bool boat)
	{
		static const char* kStyled[][2] = {
			{ "vehSpeedNeedle", "needle_speed" },
			{ "vehRpmPointer", "pointer_rpm" },
			{ "vehFuelNeedle", "needle_fuel" },
			{ "vehCondNeedle", "needle_cond" },
		};
		char path[96];
		sprintf_s(path, "drivables\\interface\\dashboard\\cluster_%s%s%s.dds", style, fuel ? "" : "_nofuel",
			boat ? "_boat" : DashboardPolicy::Units(speedUnits) == DashboardPolicy::kKmh ? "_kmh" : "");
		TileString(HudTileChild(root, "vehCluster"), "filename", path);
		for (auto& e : kStyled) {
			sprintf_s(path, "drivables\\interface\\dashboard\\%s_%s.dds", e[1], style);
			TileString(HudTileChild(root, e[0]), "filename", path);
		}
	}

	static void SetGlyph(UInt8* root, const char* tileName, const char* glyph)
	{
		char path[80];
		sprintf_s(path, "drivables\\interface\\dashboard\\glyph_%s.dds", glyph);
		TileString(HudTileChild(root, tileName), "filename", path);
	}

	static VertibirdHardpoints::Payload CurrentShipPayload(const Config& config)
	{
		return UsesRotorcraftPresentation(config) ? VertibirdHardpoints::Stores(config.vertibirdPayload)
			: config.nukeBay ? VertibirdHardpoints::kNuke : VertibirdHardpoints::kGuided;
	}

	void Update(TESObjectREFR* veh, float dt, const Frame& frame)
	{
		RoadInstruments::Update(veh, dt, frame);
		DrivingHeadingStrip::Update(veh, frame.config, frame.heading, frame.mountComplete);
		UInt8* root = HudRootTile();
		UInt8* bkg = HudTileChild(root, "vehCluster");
		if (!s_hudLogged) {
			s_hudLogged = true;
			Log("cluster tiles %s", bkg ? "found" : "missing (uio not installed?)");
		}
		if ((frame.config.fixedWing || IsVtolAircraft(frame.config)) && !frame.config.flightHud) {
			Hide();
			return;
		}
		if (frame.config.fixedWing) {
			PlaneDashboard::Update(root,veh,dt,frame);
			bool gunArmed=frame.config.weaponLow&&!frame.gunStowed
				&&DashboardAccess::Tier(frame.vehicleID,frame.config)>=frame.config.weaponTier;
			FixedWingGunSight::Show(gunArmed?DrivingWeapons::AimPoint():nullptr);
			s_hudShown=true;
		}
		else if (IsVtolAircraft(frame.config)) {
			VertibirdDashboard::Update(root,veh,dt,frame);
			s_hudShown=true;
			bool gunArmed=frame.config.weaponLow&&!frame.gunStowed&&DashboardAccess::Tier(frame.vehicleID, frame.config)>=frame.config.weaponTier;
			if(root&&(gunArmed?1:0)!=s_hudReticle) {
				s_hudReticle=gunArmed?1:0;
				TileFloat((UInt8*)AircraftDashboard::Child((Tile*)root,"vehReticle"),"visible",gunArmed?1.0f:0);
			}
		}
		else if (bkg) {
			bool holo = !frame.config.boat && !_stricmp(frame.config.hudStyle, "holo");
			bool roadVehicle = !frame.config.boat && !holo && HasRoadDashboard(frame.config);
			bool roadClusterVisible = roadVehicle
				&& DashboardPolicy::RoadVisible(frame.config.roadDashboardMode);
			bool clusterVisible = roadClusterVisible || frame.config.boat;
			DashboardPolicy::BootFrame dashboardBoot;
			if (!s_hudShown) {
				s_hudShown = true;
				if (roadVehicle || frame.config.boat)
					ApplyClusterStyle(root, frame.config.boat && !_stricmp(frame.config.hudStyle, "holo") ? "utility" : frame.config.hudStyle,
						frame.config.speedUnits, frame.config.fuelOn != 0, frame.config.boat != 0);
				TileFloat(bkg, "_speedometer", frame.config.boat ? 0 : 1.0f);
				TileFloat(bkg, "_baseWidth", frame.config.boat ? 104.0f : 300.0f);
				TileFloat(bkg, "_scale",
					roadVehicle ? DashboardPolicy::RoadScale(frame.config.roadDashboardMode) : 1.0f);
				TileFloat(bkg, "visible", clusterVisible ? 1.0f : 0);
				TileFloat(HudTileChild(root, "vehHoloFrame"), "visible",
					holo && !frame.config.ascendHold ? 1.0f : 0);
				if (!clusterVisible && !holo) {
					s_hudLamps = 0;
					TileFloat(HudTileChild(root, "vehLampFuel"), "visible", 0);
					TileFloat(HudTileChild(root, "vehLampEng"), "visible", 0);
					TileFloat(HudTileChild(root, "vehLampBoost"), "visible", 0);
					TileFloat(HudTileChild(root, "vehLampBoostSpent"), "visible", 0);
				}
			}
			if (roadClusterVisible) {
				bool wasBooting = s_dashboardBoot.active;
				dashboardBoot = DashboardPolicy::AdvanceBoot(
					s_dashboardBoot, dt, frame.mountComplete);
				int alpha = (int)(dashboardBoot.alpha * 255.0f + 0.5f);
				if (alpha != s_hudBootAlpha) {
					s_hudBootAlpha = alpha;
					TileFloat(bkg, "_bootAlpha", (float)alpha);
				}
				if (wasBooting && !s_dashboardBoot.active)
					Log("hud: dashboard boot complete");
			}
			else if (s_hudBootAlpha != 255) {
				s_hudBootAlpha = 255;
				TileFloat(bkg, "_bootAlpha", 255.0f);
			}
			if (holo && !frame.config.ascendHold) {
				float frac = frame.config.topSpeed > 1.0f ? fabsf(frame.speed) / frame.config.topSpeed : 0;
				if (frac > 1.0f) frac = 1.0f;
				s_hudHoloFill = Approach(s_hudHoloFill, frac, 8.0f, dt);
				//normal running tops out shy of the cap, boost overcharges into it
				float span = 328.0f * (frame.boost ? 1.0f : 0.93f);
				TileFloat(HudTileChild(root, "vehHoloFill"), "width", 4.0f + s_hudHoloFill * span);
				TileFloat(HudTileChild(root, "vehHoloBoost"), "visible", frame.boost ? 1.0f : 0);
			}
			if (holo && frame.config.hoverBike) {
				if (!s_hudFlightOn) {
					s_hudFlightOn = true;
					s_hudMslLamp = -2;
					s_hudAltCache = s_hudSpdCache = s_hudHdgCache = -1;
					memset(s_flightPaneText, 0, sizeof(s_flightPaneText));
					s_flightTtiTenths = -2;
					TileFloat(HudTileChild(root, "vehHoloFlight"), "_rotorcraft",
						IsVtolAircraft(frame.config) ? 1.0f : 0);
					TileString(HudTileChild(root, "vehMslLbl"), "string", VertibirdHardpoints::Label(CurrentShipPayload(frame.config)));
					TileFloat(HudTileChild(root, "vehHoloFlight"), "visible", 1.0f);
					if (frame.config.ascendHold)
						TileFloat(HudTileChild(root, "vehHoloFlight"), "y", 832.0f);
				}
				UpdateMissileTimeHud(root, frame);
				FlightPaneText(root, 5, "vehThermalMode", ThermalView::ModeLabel());
				s_hudFlightT += dt;
				if (s_hudFlightT > 0.15f) {
					s_hudFlightT = 0;
					float altM = -1.0f;
					if (frame.flight.supportEverSeen
						&& frame.flight.supportAge < 1.0f
						&& std::isfinite(frame.flight.supportGap))
						altM = (std::max)(0.0f, frame.flight.supportGap / 70.0f);
					else {
						altM = DashboardAccess::GroundAltitude(veh);
					}
					char vb[16];
					int altI = !std::isfinite(altM) || altM < 0 ? -2 : (int)altM;
					if (altI != s_hudAltCache) {
						if (altI == -2 || s_hudAltCache == -2)
							Log("flight alt: veh %08X %s z %.0f support %u gap %.0f age %.2f",
								frame.vehicleID, altI == -2 ? "unavailable" : "recovered",
								veh->position.z, frame.flight.supportEverSeen,
								frame.flight.supportGap, frame.flight.supportAge);
						s_hudAltCache = altI;
						if (altI == -2) strcpy_s(vb, "---");
						else sprintf_s(vb, "%d", altI);
						TileString(HudTileChild(root, "vehAltVal"), "string", vb);
					}
					int spdI = (int)(fabsf(frame.speed) / 70.0f + 0.5f);
					if (spdI != s_hudSpdCache) {
						s_hudSpdCache = spdI;
						sprintf_s(vb, "%d", spdI);
						TileString(HudTileChild(root, "vehSpdVal"), "string", vb);
					}
					int hdg = (int)(frame.heading * 57.29578f);
					hdg = ((hdg % 360) + 360) % 360;
					if (hdg != s_hudHdgCache) {
						s_hudHdgCache = hdg;
						sprintf_s(vb, "%03d", hdg);
						TileString(HudTileChild(root, "vehHdgVal"), "string", vb);
					}
					UpdateFlightAssistHud(root, altM, frame);
					VertibirdHardpoints::Payload payload = CurrentShipPayload(frame.config);
					if (s_hudPayload != payload || s_hudMslLamp == -1) {
						s_hudPayload = payload;
						TileString(HudTileChild(root, "vehMslLbl"), "string", VertibirdHardpoints::Label(payload));
					}
					int msl = !frame.config.missileLow ? -1
						: (frame.missileCooldown <= 0 ? 0 : (int)(frame.missileCooldown + 0.99f));
					if (msl == 0 && payload == VertibirdHardpoints::kGuided && ThermalView::LockTargetID()) msl = -3;
					if (s_mslCueTimer > 0) {
						s_mslCueTimer -= dt;
						msl = -4;
					}
					if (msl != s_hudMslLamp) {
						s_hudMslLamp = msl;
						char mb[8];
						if (msl == -4) strcpy_s(mb, s_mslCue ? s_mslCue : "-");
						else if (msl == -3) strcpy_s(mb, "LOCK");
						else if (msl < 0) strcpy_s(mb, "-");
						else if (msl == 0) strcpy_s(mb, "RDY");
						else sprintf_s(mb, "%d", msl);
						TileString(HudTileChild(root, "vehMslVal"), "string", mb);
					}
				}
			}

			if (roadClusterVisible) {
				float displaySpeed = DashboardPolicy::DisplaySpeed(frame.speed, frame.config.speedUnits);
				float speedFrac = DashboardPolicy::DialFraction(displaySpeed, frame.config.speedUnits);
				if (dashboardBoot.active)
					s_hudSpeedAng = kDialD0 + dashboardBoot.sweep * (kDialD1 - kDialD0);
				else
					s_hudSpeedAng = Approach(s_hudSpeedAng,
						kDialD0 + speedFrac * (kDialD1 - kDialD0), 10.0f, dt);
				TileFloat(HudTileChild(root, "vehSpeedNeedle"), "_ang", s_hudSpeedAng);

				float rpmFrac = frame.rpm > kDialRpm ? 1.0f : frame.rpm / kDialRpm;
				if (dashboardBoot.active)
					s_hudRpmAng = kDialD0 + dashboardBoot.sweep * (kDialD1 - kDialD0);
				else
					s_hudRpmAng = Approach(s_hudRpmAng,
						kDialD0 + rpmFrac * (kDialD1 - kDialD0), 12.0f, dt);
				TileFloat(HudTileChild(root, "vehRpmPointer"), "_ang", s_hudRpmAng);

				int speedValue = (int)displaySpeed;
				if (speedValue != s_hudSpeedValue) {
					s_hudSpeedValue = speedValue;
					int v = speedValue < 0 ? 0 : (speedValue > 999 ? 999 : speedValue);
					int digit[3] = { (v / 100) % 10, (v / 10) % 10, v % 10 };
					bool leading = true;
					for (int i = 0; i < 3; i++) {
						if (digit[i] || i == 2) leading = false;
						char name[16], g[8];
						sprintf_s(name, "vehSpeedD%d", i);
						if (leading) strcpy_s(g, "blank");
						else { g[0] = (char)('0' + digit[i]); g[1] = 0; }
						SetGlyph(root, name, g);
					}
				}
				int gs;
				if (!frame.engineOn) gs = 0;
				else if (frame.speed < -1.0f) gs = 1;
				else if (frame.throttle == 0 && fabsf(frame.speed) < 2.0f) gs = 2;
				else gs = 10 + frame.gear;
				if (gs != s_hudGearState) {
					s_hudGearState = gs;
					char gb[8];
					//"E" would read as the fuel gauge's empty mark, so engine-off is a dash
					if (gs == 0) strcpy_s(gb, "dash");
					else if (gs == 1) strcpy_s(gb, "R");
					else if (gs == 2) strcpy_s(gb, "N");
					else { gb[0] = (char)('0' + (frame.gear % 10)); gb[1] = 0; }
					SetGlyph(root, "vehGearGlyph", gb);
				}
			}
			TileFloat(bkg, "_fuelAvailable", frame.config.fuelOn ? 1.0f : 0);
			float fuel = 1.0f;
			float cond = 1.0f;
			if (clusterVisible || holo) {
				if (frame.config.fuelOn && frame.config.fuelCap > 0) {
					fuel = DashboardAccess::Fuel(frame.vehicleID, frame.config) / frame.config.fuelCap;
					fuel = fuel < 0 ? 0 : (fuel > 1.0f ? 1.0f : fuel);
				}
				cond = DashboardAccess::HealthPercent(veh) * 0.01f;
				cond = cond < 0 ? 0 : (cond > 1.0f ? 1.0f : cond);
				if (clusterVisible) {
					s_hudFuelAng = Approach(s_hudFuelAng,
						kFuelD0 + fuel * kFuelSweep, 5.0f, dt);
					TileFloat(HudTileChild(root, "vehFuelNeedle"), "_ang", s_hudFuelAng);
					s_hudCondAng = Approach(s_hudCondAng,
						kCondD0 + cond * kCondSweep, 5.0f, dt);
					TileFloat(HudTileChild(root, "vehCondNeedle"), "_ang", s_hudCondAng);
				}
			}

			//the mounted gun aims at the reticle, so an armed vehicle shows one
			bool gunArmed = frame.config.weaponLow && !frame.gunStowed
				&& DashboardAccess::Tier(frame.vehicleID, frame.config) >= frame.config.weaponTier;
			//a turret ride shows where the turret points over the hull, the main gun's reload
			//and the missile state beside the cluster, the hull turns under a fixed camera
			int tankPane = clusterVisible && UsesTankTurret(frame.config) && gunArmed ? 1 : 0;
			int flameMode = tankPane && frame.config.flamerLow ? (TankFlamer::Overheated() ? 2 : 1) : 0;
			if (flameMode != s_hudFlameMode) {
				s_hudFlameMode = flameMode;
				TileFloat(HudTileChild(root, "vehTankFlame"), "visible", flameMode ? 1.0f : 0);
				TileString(HudTileChild(root, "vehTankFlame"), "string", flameMode == 2 ? "COOL" : "FLAME");
				s_hudFlameHeat = -1;
			}
			if (flameMode) {
				int heat = (int)(TankFlamer::Heat() * 100.0f);
				if (heat != s_hudFlameHeat) {
					s_hudFlameHeat = heat;
					TileFloat(HudTileChild(root, "vehTankFlameFill"), "_heat", heat * 0.01f);
				}
			}
			if (tankPane != s_hudTankPane) {
				s_hudTankPane = tankPane;
				TileFloat(HudTileChild(root, "vehTankRose"), "visible", tankPane ? 1.0f : 0);
				if (!tankPane) {
					TileFloat(HudTileChild(root, "vehTankMslLamp"), "visible", 0);
					TileFloat(HudTileChild(root, "vehTankMslSpent"), "visible", 0);
				}
				s_hudTankMsl = -99;
				s_hudTankFill = -1;
			}
			if (tankPane) {
				//the pointer turns clockwise with a rising angle, a left bearing is a negative one
				TileFloat(HudTileChild(root, "vehTankTurret"), "_ang", -frame.turretYaw * 57.29578f);
				float fill = frame.gunReload < 0 ? 0 : (frame.gunReload > 1.0f ? 1.0f : frame.gunReload);
				if (fabsf(fill - s_hudTankFill) > 0.01f) {
					s_hudTankFill = fill;
					TileFloat(HudTileChild(root, "vehTankReloadFill"), "_fill", fill);
				}
				//one lens: lit when a salvo is ready, spent while it cools, blinking spent on a refusal
				int msl = !frame.config.missileLow ? 0 : frame.missileCooldown <= 0 ? 1 : 2;
				if (s_mslCueTimer > 0) {
					s_mslCueTimer -= dt;
					msl = ((int)(s_mslCueTimer * 6.0f) & 1) ? 2 : 0;
				}
				if (msl != s_hudTankMsl) {
					s_hudTankMsl = msl;
					TileFloat(HudTileChild(root, "vehTankMslLamp"), "visible", msl == 1 ? 1.0f : 0);
					TileFloat(HudTileChild(root, "vehTankMslSpent"), "visible", msl == 2 ? 1.0f : 0);
				}
			}
			if ((gunArmed ? 1 : 0) != s_hudReticle) {
				s_hudReticle = gunArmed ? 1 : 0;
				TileFloat(HudTileChild(root, "vehReticle"), "visible",
					gunArmed ? 1.0f : 0);
			}
			if (clusterVisible || holo) {
				int lamps = 0;
				if (dashboardBoot.lampTest) {
					lamps = kLamp_Eng | (frame.config.fuelOn ? kLamp_Fuel : 0);
					if (frame.config.boostOn) lamps |= kLamp_Boost;
				}
				else {
					if (frame.config.fuelOn && fuel < kLampFuelPct) lamps |= kLamp_Fuel;
					if (cond < kLampEngPct) lamps |= kLamp_Eng;
					if (!holo) {
						if (frame.boost) lamps |= kLamp_Boost;
						else if (frame.config.boostOn && frame.boostBlocked) lamps |= kLamp_BoostSpent;
					}
				}
				if (lamps != s_hudLamps) {
					s_hudLamps = lamps;
					TileFloat(HudTileChild(root, "vehLampFuel"), "visible", (lamps & kLamp_Fuel) ? 1.0f : 0);
					TileFloat(HudTileChild(root, "vehLampEng"), "visible", (lamps & kLamp_Eng) ? 1.0f : 0);
					TileFloat(HudTileChild(root, "vehLampBoost"), "visible", (lamps & kLamp_Boost) ? 1.0f : 0);
					TileFloat(HudTileChild(root, "vehLampBoostSpent"), "visible", (lamps & kLamp_BoostSpent) ? 1.0f : 0);
				}
			}
		}
	}

	void BeginBoot(bool enabled) { DashboardPolicy::BeginBoot(s_dashboardBoot, enabled); }
	void ResetLog() { s_hudLogged = false; }
	void ResetWeapons() { s_hudPayload = -1; s_mslCueTimer = 0; s_hudFlameMode = s_hudFlameHeat = -1; }
	void MissileCue(const char* text, float duration)
	{
		s_mslCue = text;
		s_mslCueTimer = duration;
		s_hudMslLamp = -99;
	}
}
