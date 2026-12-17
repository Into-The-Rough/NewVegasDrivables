#include "nvse/GameAPI.h"
#include "nvse/GameOSDepend.h"
#include "Hints.h"
#include "HintsPolicy.h"
#include "RideControls.h"
#include "ConfigMenu.h"
#include "Plane.h"
#include "MountNoun.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace Drivables::Hints
{
	using namespace HintsPolicy;

	constexpr float kWalkPace = 100.0f;	//units per second
	//a ride with a walk clip counts as moving at this share of it, the gait ladder's own test
	constexpr float kMovingShare = 0.5f;
	constexpr float kStandStill = 25.0f;
	constexpr float kHaltSeconds = 3.0f;
	constexpr float kGaitNoticeSeconds = 10.0f;
	constexpr float kAfterRideSeconds = 30.0f;
	constexpr float kChoiceSettle = 2.0f;
	constexpr float kSaveDelay = 2.0f;

	static Settings s_settings;
	static Progress s_progress;
	static Runtime s_runtime;
	static Output s_output;
	static bool s_loaded = false;
	static bool s_dirty = false;
	static float s_saveTimer = 0;
	static bool s_riding = false;
	static Ride s_ride = Ride::OnFoot;
	static Ride s_lastRide = Ride::OnFoot;
	static char s_mountNoun[24] = "horse";
	static uint8_t s_mountAbilities = 0;
	static char s_mountHorn[24] = "";
	static float s_afterRide = 0;
	static float s_rideTime = 0;
	static float s_speed = 0;
	static float s_lastX = 0, s_lastY = 0;
	static bool s_havePosition = false;
	static bool s_calm = false;
	static int s_loggedCard = -1;
	static bool s_choicePostponed = false;
	static bool s_vehicleChoice = false;
	static bool s_inspectionShown = false;
	static unsigned s_horseGuides = 0;
	static unsigned s_readGuides = 0;
	static float s_haltTime = 0;
	static int s_gait = -1;
	static float s_gaitNotice = 0;

	static void IniPath(char (&path)[MAX_PATH])
	{
		GetModuleFileNameA(nullptr, path, sizeof(path));
		if (char* slash = strrchr(path, '\\')) *slash = 0;
		strcat_s(path, "\\Data\\config\\NewVegasDrivables_hints.ini");
	}

	static void Load()
	{
		if (s_loaded) return;
		s_loaded = true;
		char path[MAX_PATH];
		IniPath(path);
		int mode = GetPrivateProfileIntA("Hints", "iMode", -1, path);
		s_progress.mode = mode > 0 ? HintMode::On : mode == 0 ? HintMode::Off : HintMode::Unasked;
		s_inspectionShown = GetPrivateProfileIntA("Hints", "bInspectionShown", 0, path) != 0;
		s_readGuides = GetPrivateProfileIntA("Hints", "iReadGuides", 0, path);
		s_horseGuides = GetPrivateProfileIntA("Hints", "iHorseGuides", 0, path);
		static char learned[4096], shown[4096], seconds[32];
		GetPrivateProfileStringA("Hints", "sLearned", "", learned, sizeof(learned), path);
		GetPrivateProfileStringA("Hints", "sShown", "", shown, sizeof(shown), path);
		LoadLists(s_progress, learned, shown);
		if (LearnHorseGuides(s_progress, s_runtime, s_horseGuides)) s_dirty = true;
		GetPrivateProfileStringA("Hints", "fCardSeconds", "8", seconds, sizeof(seconds), path);
		float cardSeconds = (float)atof(seconds);
		s_settings.cardSeconds = std::isfinite(cardSeconds) && cardSeconds >= 3.0f && cardSeconds <= 120.0f ? cardSeconds : 8.0f;
		int maxShows = GetPrivateProfileIntA("Hints", "iMaxShows", 2, path);
		s_settings.maxShows = maxShows < 1 ? 1 : maxShows > 20 ? 20 : (unsigned)maxShows;
		s_settings.repeatCards = GetPrivateProfileIntA("Hints", "iRepeatCards", 1, path) != 0;
		unsigned count = 0;
		for (unsigned i = 0; i < kHintCount; i++) if (s_progress.learned[i]) count++;
		Log("hints: mode %d, %u of %u learned, card %.0fs, %u showings", (int)s_progress.mode, count, kHintCount,
			s_settings.cardSeconds, s_settings.maxShows);
	}

	static void Save()
	{
		char path[MAX_PATH];
		IniPath(path);
		char value[32];
		snprintf(value, sizeof(value), "%d", (int)s_progress.mode);
		bool ok = WritePrivateProfileStringA("Hints", "iMode", value, path) != 0;
		ok &= WritePrivateProfileStringA("Hints", "bInspectionShown", s_inspectionShown ? "1" : "0", path) != 0;
		snprintf(value, sizeof(value), "%u", s_readGuides);
		ok &= WritePrivateProfileStringA("Hints", "iReadGuides", value, path) != 0;
		snprintf(value, sizeof(value), "%u", s_horseGuides);
		ok &= WritePrivateProfileStringA("Hints", "iHorseGuides", value, path) != 0;
		ok &= WritePrivateProfileStringA("Hints", "sLearned", SaveLearned(s_progress).c_str(), path) != 0;
		ok &= WritePrivateProfileStringA("Hints", "sShown", SaveShown(s_progress).c_str(), path) != 0;
		snprintf(value, sizeof(value), "%g", s_settings.cardSeconds);
		ok &= WritePrivateProfileStringA("Hints", "fCardSeconds", value, path) != 0;
		snprintf(value, sizeof(value), "%u", s_settings.maxShows);
		ok &= WritePrivateProfileStringA("Hints", "iMaxShows", value, path) != 0;
		ok &= WritePrivateProfileStringA("Hints", "iRepeatCards", s_settings.repeatCards ? "1" : "0", path) != 0;
		if (!ok) Log("hints: progress save failed error %u", GetLastError());
		s_dirty = false;
		s_saveTimer = 0;
	}

	static uint64_t KitBindingsAvailable()
	{
		uint64_t mask = 0;
		for (Action action : {Action::WeaponToggle, Action::Aim, Action::Fire})
			if (PadLabel(Ride::Car, action, RideControls::KitPadCode(action))) mask |= 1ull << (unsigned)action;
		return mask;
	}

	void Update(const Inputs& in, float dt)
	{
		Load();
		if (!(dt >= 0)) dt = 0;
		if (dt > 0.1f) dt = 0.1f;
		if (s_havePosition && dt > 0) {
			float dx = in.x - s_lastX, dy = in.y - s_lastY;
			float speed = sqrtf(dx * dx + dy * dy) / dt;
			if (std::isfinite(speed) && speed < 5000.0f) s_speed += (speed - s_speed) * (dt * 6.0f < 1.0f ? dt * 6.0f : 1.0f);
		}
		s_lastX = in.x; s_lastY = in.y;
		s_havePosition = true;

		bool riding = in.riding && in.ride != Ride::OnFoot;
		Ride ride = riding ? in.ride : Ride::OnFoot;
		if (riding != s_riding || ride != s_ride) {
			if (s_riding && !riding) {
				s_lastRide = s_ride;
				s_afterRide = kAfterRideSeconds;
			}
			s_riding = riding;
			s_ride = ride;
			s_rideTime = 0;
			s_choicePostponed = false;
			s_haltTime = 0;
			s_gait = -1;
			s_gaitNotice = 0;
		}
		s_rideTime += dt;
		if (s_afterRide > 0) s_afterRide -= dt;
		s_haltTime = s_riding && s_speed < kStandStill ? s_haltTime + dt : 0;
		if (s_gaitNotice > 0) s_gaitNotice -= dt;
		int gait = s_riding ? in.gait : -1;
		if (gait >= 0 && s_gait >= 0 && gait != s_gait) s_gaitNotice = kGaitNoticeSeconds;
		s_gait = gait;
		s_calm = in.calm;

		Frame frame;
		frame.ride = s_ride;
		frame.lastRide = s_lastRide;
		frame.nuclearRack = in.nuclearRack;
		frame.mountAbilities = in.mountAbilities;
		s_mountAbilities = in.mountAbilities;
		strncpy_s(s_mountNoun, in.mountNoun, _TRUNCATE);
		strncpy_s(s_mountHorn, in.mountHorn, _TRUNCATE);
		frame.pad = RideControls::PadUsedLast();
		frame.aerobatics = s_ride == Ride::Plane && Plane::ManualAerobatics();
		uint64_t states = 0;
		if (s_riding) {
			float movingPace = in.walkSpeed > 0 ? in.walkSpeed * kMovingShare : kWalkPace;
			bool moving = s_speed > movingPace;
			states |= Bit(State::OnRide);
			if (s_speed < kStandStill) states |= Bit(State::Stopped);
			if (moving) states |= Bit(State::Moving);
			if (moving && in.viewSteer) states |= Bit(State::ViewSteer);
			if (s_gaitNotice > 0) states |= Bit(State::GaitChanged);
			if (s_haltTime >= kHaltSeconds) states |= Bit(State::Halted);
			if (in.horseTired) states |= Bit(State::HorseTired);
			if (in.nearDoor) states |= Bit(State::NearDoor);
			if (moving && in.railsNear) states |= Bit(State::RailsNear);
			if (in.horseUnstabled && s_ride == Ride::Horse) states |= Bit(State::UnstabledHorse);
			if (in.horseUnnamed && s_ride == Ride::Horse) states |= Bit(State::HorseUnnamed);
			if (in.horseGhoul && s_ride == Ride::Horse) states |= Bit(State::GhoulHorse);
			if (in.kitGuns) states |= Bit(State::KitGuns);
			if (in.kitFlames) states |= Bit(State::KitFlames);
			if (in.kitCannon) states |= Bit(State::KitCannon);
			if (in.kitBoostFire) states |= Bit(State::KitBoostFire);
			if (in.kitSpikes) states |= Bit(State::KitSpikes);
			if (in.kitBlades) states |= Bit(State::KitBlades);
		}
		else if (s_afterRide > 0) states |= Bit(State::AfterRide);
		if (in.airborne) states |= Bit(State::InAir);
		if (in.night) states |= Bit(State::Night);
		if (in.inTrouble) states |= Bit(State::InTrouble);
		if (s_riding && in.bailout) states |= Bit(State::Bailout);
		if (s_riding && in.whipAir) states |= Bit(State::WhipAir);
		if (in.fighting) states |= Bit(State::Fighting);
		if (in.weaponOut) states |= Bit(State::WeaponOut);
		if (in.engineOff) states |= Bit(State::EngineOff);
		if (in.nearPost) states |= Bit(State::NearPost);
		if (s_riding && in.fuelLow) states |= Bit(State::FuelLow);
		if (s_riding && in.feedRail) states |= Bit(State::FeedRail);
		if (in.inRace) states |= Bit(State::InRace);
		if (!s_riding && in.horseBeside) states |= Bit(State::HorseBeside);
		if (!s_riding && in.passenger) states |= Bit(State::Passenger);
		if (!s_riding && in.passengerThermal) states |= Bit(State::PassengerThermal);
		if (!s_riding && in.passengerPilot) states |= Bit(State::PassengerPilot);
		if (!s_riding && in.passenger && !in.passengerPilot) states |= Bit(State::PassengerDriver);
		if (!s_riding && in.passengerKillCam) states |= Bit(State::PassengerKillCam);
		if (!s_riding && in.passengerGuns) states |= Bit(State::PassengerGuns);
		if (!s_riding && in.horseElsewhere && s_lastRide == Ride::Horse && s_afterRide > 0) states |= Bit(State::HorseElsewhere);
		if (in.underCanopy) states |= Bit(State::UnderCanopy);
		if (s_riding && in.loaded) states |= Bit(State::Loaded);
		if (s_riding && in.hurt) states |= Bit(State::Hurt);
		if (!s_riding && in.horseLame) states |= Bit(State::HorseLame);
		if (s_riding && in.missileInbound) states |= Bit(State::MissileInbound);
		if (s_riding && in.missileCamera) states |= Bit(State::MissileCamera);
		if (s_riding && in.gunLead) states |= Bit(State::GunLead);
		if (s_riding && in.cockpit) states |= Bit(State::Cockpit);
		if (s_riding && in.periscope) states |= Bit(State::Periscope);
		if (s_riding && in.sightReady) states |= Bit(State::SightReady);
		if (s_riding && in.gunnerSight) states |= Bit(State::GunnerSight);
		if (s_riding && in.trailerNear) states |= Bit(State::TrailerNear);
		if (s_riding && in.trailerHitched) states |= Bit(State::TrailerHitched);
		if (s_riding && in.tyreFlat) states |= Bit(State::TyreFlat);
		if (s_riding && in.cleaner) states |= Bit(State::Cleaner);
		if (s_riding && in.loaderTravel) states |= Bit(State::LoaderTravel);
		if (s_riding && in.loaderWork) states |= Bit(State::LoaderWork);
		if (s_riding && in.loaderBlocked) states |= Bit(State::LoaderBlocked);
		if (s_riding && in.crusherBed && s_settings.repeatCards && s_haltTime >= 0.5f && !in.airborne && !in.fighting && !in.inRace && !in.inTrouble)
			states |= Bit(State::CrusherBed);
		frame.states = states;
		frame.calm = in.calm && !ChoicePending();
		frame.feedback = in.feedback;
		if (frame.pad && (in.kitGuns || in.kitFlames || in.kitCannon))
			frame.kitAvailable = KitBindingsAvailable() & ~in.unavailable;
		frame.available = (s_ride == Ride::OnFoot ? ~0ull : RideControls::PresentMask()) & ~in.unavailable;
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		for (unsigned i = 0; i < RideControls::kActionCount; i++) {
			Action action = (Action)i;
			bool bound;
			if (frame.pad) bound = PadLabel(s_ride, action, RideControls::PadCode(action)) != nullptr;
			else {
				RideControls::Binding binding = RideControls::KeyBinding(action);
				bound = binding.source == RideControls::Source::Key && binding.code;
				if (binding.source == RideControls::Source::Control && input && binding.code < MAX_CONTROL_BIND)
					bound = (input->keyBinds[binding.code] != 0xFF && input->keyBinds[binding.code] != 0)
						|| input->mouseBinds[binding.code] < 10;
			}
			if (!bound) frame.available &= ~(1ull << i);
		}
		for (unsigned i = 0; i < RideControls::kActionCount; i++)
			frame.pressed[i] = RideControls::Pressed((Action)i);

		s_output = HintsPolicy::Update(s_runtime, s_progress, s_settings, frame, dt);
		if (s_output.dirty) s_dirty = true;
		{
			static unsigned loggedAlerts = 0;
			unsigned mask = 0;
			for (unsigned i = 0; i < s_output.alertCount; i++) if (s_output.alerts[i] >= 0) mask |= 1u << (s_output.alerts[i] & 31);
			if (mask != loggedAlerts) {
				loggedAlerts = mask;
				for (unsigned i = 0; i < s_output.alertCount; i++) Log("hints: alert %s", kHints[s_output.alerts[i]].id);
			}
		}
		if (s_output.card != s_loggedCard) {
			if (s_output.card >= 0) Log("hints: showing %s", kHints[s_output.card].id);
			s_loggedCard = s_output.card;
		}
		s_saveTimer += dt;
		if (s_dirty && s_saveTimer >= kSaveDelay) Save();
	}

	bool NoticeSeen(const char* key)
	{
		char path[MAX_PATH];
		IniPath(path);
		return GetPrivateProfileIntA("Notices", key, 0, path) != 0;
	}

	void NoticeShown(const char* key)
	{
		char path[MAX_PATH];
		IniPath(path);
		if (!WritePrivateProfileStringA("Notices", key, "1", path)) Log("hints: notice %s not saved", key);
	}

	void Used(const char* id)
	{
		Load();
		int index = Find(id);
		if (index < 0) {
			Log("hints: unknown hint %s", id);
			return;
		}
		if (!MarkLearned(s_progress, s_runtime, (unsigned)index)) return;
		s_dirty = true;
		Log("hints: learned %s", id);
	}

	static void ScanName(UInt32 scan, char (&out)[48])
	{
		LONG code = (LONG)((scan & 0x7F) << 16) | ((scan & 0x80) ? (1 << 24) : 0);
		if (!scan || !GetKeyNameTextA(code, out, sizeof(out))) snprintf(out, sizeof(out), scan ? "KEY %02X" : "UNBOUND", scan);
		_strupr_s(out);
	}

	static void MouseName(UInt8 button, char (&out)[48])
	{
		static const char* const kNames[] = { "LMB", "RMB", "MMB" };
		if (button < 3) strcpy_s(out, kNames[button]);
		else if (button == 8 || button == 9) strcpy_s(out, button == 8 ? "WHEEL UP" : "WHEEL DOWN");
		else snprintf(out, sizeof(out), "MOUSE %u", button + 1);
	}

	static void BoundControl(uint8_t control, bool pad, char (&out)[48])
	{
		strcpy_s(out, "UNBOUND");
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		if (!input || control >= MAX_CONTROL_BIND) return;
		if (pad) {
			uint8_t code = RideControls::ResolvePad(RideControls::PadControl(control), input->controllerBinds);
			if (const char* name = PadLabel(Ride::OnFoot, Action::Count, code)) strcpy_s(out, name);
		} else if (input->keyBinds[control] != 0xFF && input->keyBinds[control] != 0) {
			static uint8_t scans[MAX_CONTROL_BIND] = {};
			static char names[MAX_CONTROL_BIND][48] = {};
			if (scans[control] != input->keyBinds[control]) {
				scans[control] = input->keyBinds[control];
				ScanName(scans[control], names[control]);
			}
			strcpy_s(out, names[control]);
		} else if (input->mouseBinds[control] < 10)
			MouseName(input->mouseBinds[control], out);
	}

	//cards and the tips page share this, true when the pad press is a hold
	static bool Label(Ride ride, Action action, bool pad, uint8_t code, char (&out)[48])
	{
		if (pad) {
			if (const char* name = PadLabel(ride, action, code)) {
				strcpy_s(out, name);
				return action == Action::Recover;
			}
			strcpy_s(out, "UNBOUND");
			return false;
		}
		RideControls::Binding binding = RideControls::KeyBinding(action);
		if (binding.source == RideControls::Source::Key) {
			ScanName(binding.code, out);
			return false;
		}
		if (binding.source == RideControls::Source::Control) BoundControl(binding.code, false, out);
		else strcpy_s(out, "UNBOUND");
		return false;
	}

	//horn is the mount in hand's own name for its horn clip
	static bool Format(int hint, Ride ride, bool pad, const uint8_t* codes, const char* noun, Card& out, const char* horn = nullptr)
	{
		out = Card();
		if (hint < 0 || (unsigned)hint >= kHintCount) return false;
		out.pad = pad;
		Segment plain;
		size_t plainLength = 0;
		bool overflow = false;
		auto flush = [&]() {
			if (!plainLength) return;
			if (out.count == Card::kSegments) overflow = true;
			else {
				plain.text[plainLength] = 0;
				out.segments[out.count++] = plain;
			}
			plain = Segment();
			plainLength = 0;
		};
		auto push = [&](const char* value, bool key) {
			if (key) {
				flush();
				if (out.count == Card::kSegments) {
					overflow = true;
					return;
				}
				Segment segment;
				segment.key = true;
				strncpy_s(segment.text, value, _TRUNCATE);
				out.segments[out.count++] = segment;
				if (!strcmp(value, "UNBOUND")) out.available = false;
				return;
			}
			for (const char* c = value; *c && !overflow; c++) {
				if (plainLength + 1 >= sizeof(plain.text)) flush();
				if (!overflow) plain.text[plainLength++] = *c;
			}
		};
		for (const char* p = Text(kHints[hint], pad); *p && !overflow;) {
			const char* close = *p == '{' ? strchr(p, '}') : nullptr;
			if (!close) {
				char one[2] = {*p++, 0};
				push(one, false);
				continue;
			}
			const char* name = p + 1;
			bool own = *name == '@';
			if (own) name++;
			size_t length = (size_t)(close - name);
			char label[48] = {};
			if (!own && MountNoun::Cased(name, length, noun, label, sizeof(label))) push(label, false);
			else if (length == 4 && !strncmp(name, "Menu", 4)) {
				if (pad) {
					push("L3", true);
					push(" + ", false);
					push("R3", true);
				} else {
					ScanName(ConfigMenu::ToggleKey(), label);
					push(label, true);
				}
			} else if (length == 5 && !strncmp(name, "Pitch", 5)) {
				push(pad ? "LEFT STICK" : "MOUSE", true);
			} else if (length == 8 && !strncmp(name, "Activate", 8)) {
				BoundControl(RideControls::kActivate, pad, label);
				push(label, true);
			} else if (length == 7 && !strncmp(name, "Forward", 7)) {
				BoundControl(RideControls::kForward, pad, label);
				push(label, true);
			} else if (length == 4 && !strncmp(name, "Back", 4)) {
				BoundControl(RideControls::kBackward, pad, label);
				push(label, true);
			} else if (length == 5 && !strncmp(name, "Ready", 5)) {
				BoundControl(RideControls::kReadyItem, pad, label);
				push(label, true);
			} else if (length == 4 && !strncmp(name, "Left", 4)) {
				BoundControl(RideControls::kLeft, pad, label);
				push(label, true);
			} else if (length == 5 && !strncmp(name, "Right", 5)) {
				BoundControl(RideControls::kRight, pad, label);
				push(label, true);
			} else if (length == 5 && !strncmp(name, "Sneak", 5)) {
				BoundControl(RideControls::kCrouch, pad, label);
				push(label, true);
			} else {
				Action action = ActionNamed(name, length);
				if (own) push(ride == Ride::Horse && action == Action::Horn && horn && horn[0] ? horn : RideControls::ActionLabel(ride, action), false);
				else {
					uint8_t code = action < Action::Count ? codes[(unsigned)action] : RideControls::kPadNone;
					if (Label(ride, action, pad, code, label)) push("Hold ", false);
					push(label, true);
				}
			}
			p = close + 1;
		}
		flush();
		return !overflow && out.count > 0;
	}

	static bool Build(int hint, float alpha, bool ticked, Card& out)
	{
		if (hint < 0 || alpha <= 0) return false;
		bool pad = RideControls::PadUsedLast();
		uint8_t codes[RideControls::kActionCount] = {};
		if (pad) {
			bool kit = KitBindings(kHints[hint].state);
			for (unsigned i = 0; i < RideControls::kActionCount; i++)
				codes[i] = kit ? RideControls::KitPadCode((Action)i) : RideControls::PadCode((Action)i);
		}
		if (!Format(hint, s_ride, pad, codes, s_mountNoun, out, s_mountHorn) || !out.available) return false;
		out.alpha = alpha;
		out.ticked = ticked;
		return true;
	}

	bool CurrentCard(Card& out) { return Build(s_output.card, s_output.alpha, s_output.ticked, out); }

	unsigned AlertCards(Card* out, unsigned capacity)
	{
		unsigned count = 0;
		for (unsigned i = 0; i < s_output.alertCount && count < capacity; i++)
			if (Build(s_output.alerts[i], s_output.alertAlpha[i], false, out[count])) count++;
		return count;
	}

	bool HasCard() { return (s_output.card >= 0 && s_output.alpha > 0) || s_output.alertCount > 0; }

	bool HasPriorityAlert()
	{
		for (unsigned i = 0; i < s_output.alertCount; ++i)
			if (PriorityAlert(kHints[s_output.alerts[i]].state)) return true;
		return false;
	}

	bool RequestVehicleChoice()
	{
		Load();
		if (s_progress.mode != HintMode::Unasked) return false;
		s_vehicleChoice = true;
		s_choicePostponed = false;
		return true;
	}

	bool VehicleChoiceWaiting() { return s_vehicleChoice; }
	bool ChoiceAnswered()
	{
		Load();
		return s_progress.mode != HintMode::Unasked;
	}
	void CancelVehicleChoice() { s_vehicleChoice = false; }
	bool InspectionGuidePending() { return Enabled() && !s_inspectionShown; }

	void InspectionGuideShown()
	{
		Load();
		if (s_inspectionShown) return;
		s_inspectionShown = true;
		Save();
	}

	bool ChoicePending()
	{
		return s_loaded && s_progress.mode == HintMode::Unasked && s_calm
			&& (s_vehicleChoice || (!s_choicePostponed && s_riding && s_ride != Ride::Parachute && s_rideTime >= kChoiceSettle && s_speed < kWalkPace));
	}

	void PostponeChoice()
	{
		s_choicePostponed = true;
		s_vehicleChoice = false;
		Log("hints: first ride choice postponed to the next ride");
	}

	void Choose(bool show)
	{
		Load();
		s_progress.mode = show ? HintMode::On : HintMode::Off;
		s_vehicleChoice = false;
		Log("hints: first ride choice, %s", show ? "show tips" : "knows the mod");
		Save();
	}

	bool Enabled() { Load(); return s_progress.mode == HintMode::On; }

	void SetEnabled(bool show)
	{
		Load();
		s_progress.mode = show ? HintMode::On : HintMode::Off;
		s_vehicleChoice = false;
		Save();
	}

	void Reset()
	{
		Load();
		HintMode mode = s_progress.mode;
		s_progress = Progress();
		s_inspectionShown = false;
		s_horseGuides = 0;
		s_readGuides = 0;
		s_progress.mode = mode;
		s_runtime = Runtime();
		s_output = Output();
		Log("hints: progress reset");
		Save();
	}

	unsigned ReadGuides()
	{
		Load();
		return s_readGuides;
	}

	void CompleteGuide(unsigned mask)
	{
		Load();
		if (!(mask & ~s_readGuides)) return;
		s_readGuides |= mask;
		Save();
	}

	unsigned HorseGuides()
	{
		Load();
		return s_horseGuides;
	}

	void CompleteHorseGuide(unsigned guides)
	{
		Load();
		bool learned = LearnHorseGuides(s_progress, s_runtime, guides);
		if (!(guides & ~s_horseGuides) && !learned) return;
		s_horseGuides |= guides;
		Save();
	}

	bool Still() { return s_havePosition && s_speed < kStandStill; }

	void MenuLabel(char (&out)[48], bool pad)
	{
		unsigned chord = RideControls::MenuChord();
		if (pad && RideControls::MenuChordMask(chord)) strcpy_s(out, RideControls::MenuChordFor(chord).name);
		else ScanName(ConfigMenu::ToggleKey(), out);
	}

	void ControlLabel(uint8_t control, char (&out)[48], bool pad)
	{
		BoundControl(control, pad, out);
	}

	void RideLabel(Ride ride, Action action, char (&out)[48], bool pad)
	{
		uint8_t codes[RideControls::kActionCount] = {};
		if (pad) RideControls::TipPadCodes(ride, codes);
		Label(ride, action, pad, codes[(unsigned)action], out);
	}

	void KeyLabel(Action action, char (&out)[48], bool pad)
	{
		Label(s_ride, action, pad, pad ? RideControls::PadCode(action) : RideControls::kPadNone, out);
	}

	unsigned TipsFor(Ride ride, unsigned* indices, unsigned capacity)
	{
		unsigned count = 0;
		for (unsigned i = 0; i < kHintCount && count < capacity; i++) {
			uint8_t scope = kHints[i].scope;
			bool match = scope == (uint8_t)ride
				|| (scope == kAnyRide && ride != Ride::OnFoot && ride != Ride::Parachute)
				|| (scope == kAircraft && (ride == Ride::Plane || ride == Ride::Vertibird || ride == Ride::Balloon));
			if (match && (s_ride != Ride::Horse || MountMatches(kHints[i], s_mountAbilities))) indices[count++] = i;
		}
		return count;
	}

	void TipText(unsigned index, Ride ride, char* out, size_t size, bool pad)
	{
		if (!size) return;
		out[0] = 0;
		if (index >= kHintCount) return;
		Ride context = kHints[index].state == State::AfterRide ? Ride::OnFoot : ride;
		uint8_t codes[RideControls::kActionCount] = {};
		if (pad) RideControls::TipPadCodes(context, codes);
		Card card;
		bool mounted = s_ride == Ride::Horse;
		if (!Format(index, context, pad, codes, mounted ? s_mountNoun : "mount", card, mounted ? s_mountHorn : nullptr)) return;
		std::string text;
		if (!card.available) text = pad ? "No controller binding. " : "No keyboard/mouse binding. ";
		for (unsigned i = 0; i < card.count; i++) {
			const Segment& segment = card.segments[i];
			if (segment.key) text += '[';
			text += segment.text;
			if (segment.key) text += ']';
		}
		strncpy_s(out, size, text.c_str(), _TRUNCATE);
	}

	bool TipLearned(unsigned index) { Load(); return index < kHintCount && s_progress.learned[index]; }

	bool Learned(const char* id)
	{
		Load();
		int index = Find(id);
		return index >= 0 && s_progress.learned[index];
	}
}
