#pragma once

#include "RideControlsPolicy.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace Drivables::HintsPolicy
{
	using RideControls::Action;
	using RideControls::Ride;

	enum class Kind : uint8_t { Basic, Comfort, Trick, Situation };

	enum class State : uint8_t
	{
		OnRide, Stopped, Moving, InAir, Night, InTrouble, Fighting, WeaponOut, EngineOff,
		AfterRide,
		HorseElsewhere,
		HorseBeside,
		NearPost,
		InRace,
		UnderCanopy,
		Loaded,
		Hurt,
		HorseLame,
		MissileInbound,
		MissileCamera,
		GunLead,
		Periscope,
		SightReady,
		GunnerSight,
		TrailerNear,
		TrailerHitched,
		TyreFlat,
		Cleaner,
		LoaderTravel,
		LoaderWork,
		LoaderBlocked,
		CrusherBed,
		ViewSteer,
		GaitChanged,
		Halted,
		HorseTired,
		NearDoor,
		Cockpit,
		UnstabledHorse,
		HorseUnnamed,
		RailsNear,
		GhoulHorse,
		Passenger,
		PassengerThermal,
		PassengerPilot,
		PassengerDriver,
		PassengerKillCam,
		PassengerGuns,
		Bailout,
		WhipAir,
		FuelLow,
		FeedRail,
		KitGuns,
		KitFlames,
		KitCannon,
		KitBoostFire,
		KitSpikes,
		KitBlades,
		Count
	};

	static_assert((unsigned)State::Count <= 64);

	constexpr uint64_t Bit(State state) { return 1ull << (unsigned)state; }

	//a scope is a Ride value or one of these groups
	constexpr uint8_t kAnyRide = 100, kAircraft = 101, kRacing = 102, kCarRace = 103;

	//what a card teaches the mount in hand to do, the card shows only on a mount that can
	enum MountNeed : uint8_t {
		kNeedCare = 1,
		kNeedKick = 2,
		kNeedRear = 4,
		kNeedJump = 8,
		kNeedGaitLadder = 16,
		kNeedBond = 32,
		kNeedHornClip = 64
	};

	struct Hint
	{
		const char* id;
		uint8_t scope;
		Kind kind;
		State state;
		const char* text;
		Action learn;
		bool learnInState;
		bool repeat = false;	//shows every time its state returns, never learned, off with iRepeatCards
		uint8_t maxShows = 0;
		const char* padText = nullptr;
		bool keyboard = false;	//what it teaches reads the keyboard only
		bool always = false; //shows with the tips off as well: controls nothing else on screen names
		uint8_t mount = 0;
		uint8_t lacks = 0; //shows only on a mount without these
	};

	constexpr Action kEvent = Action::Count;
	constexpr uint8_t R(Ride ride) { return (uint8_t)ride; }

	//{Action} is the live binding, {@Action} the ride's own name for it, {Menu} the way into the F10 menu, {Pitch} mouse or stick, {Activate}, {Forward}, {Back} and {Ready} the game's own controls
	constexpr Hint kHints[] = {
		{"any.recover", kAnyRide, Kind::Situation, State::InTrouble, "Stuck or upside down? {Recover} puts you back on your wheels once you've stopped. Also in {Menu} Garage.", Action::Recover, false},
		{"any.lights", kAnyRide, Kind::Situation, State::Night, "{Lights} {@Lights}", Action::Lights, false},
		{"any.ignition", kAnyRide, Kind::Situation, State::EngineOff, "{Ignition} {@Ignition}", Action::Ignition, false},
		{"any.weapon", kAnyRide, Kind::Situation, State::Fighting, "{WeaponToggle} Draw weapon", Action::WeaponToggle, false},
		{"any.fire", kAnyRide, Kind::Situation, State::WeaponOut, "{Fire} Fire. {Aim} Aim. Hold {Reload} to holster.", Action::Fire, false},
		{"any.load", kAnyRide, Kind::Situation, State::Loaded, "Carrying too much slows you down. Not for you? Switch off Rider load in {Menu} Settings, Driving, then APPLY.", kEvent, false},
		{"any.hurt", kAnyRide, Kind::Situation, State::Hurt, "Crippled limbs make riding harder. Not for you? Switch off Rider injuries in {Menu} Settings, Damage, then APPLY.", kEvent, false},
		{"foot.stimpak", R(Ride::OnFoot), Kind::Situation, State::HorseLame, "Your {mount} has hurt a leg. Got a Stimpak? Face the {mount}, hold {Exit} and pick Stimpak.", kEvent, false},
		{"foot.whistle", R(Ride::OnFoot), Kind::Situation, State::HorseElsewhere, "Hold {HorseCare} to call your {mount}.", kEvent, false},
		{"horse.commands", R(Ride::OnFoot), Kind::Situation, State::HorseBeside, "Tap {Activate} to ride your {mount}. Hold {Activate} for commands.", kEvent, false},
		{"foot.pet", R(Ride::OnFoot), Kind::Comfort, State::HorseBeside, "Hold {HorseCare} to give your {mount} a pat.", kEvent, false, false, 0, nullptr, false, false, kNeedCare},
		{"seat.flight", R(Ride::OnFoot), Kind::Situation, State::PassengerPilot, "Your pilot takes orders. {Forward} / {Back} for faster or slower, {Left} / {Right} for lower or higher. {Sneak} to change the plan.", kEvent, false, false, 0, "Your pilot takes orders. Left stick forward / back for faster or slower, left / right for lower or higher. {Sneak} to change the plan.", false, true},
		{"seat.pace", R(Ride::OnFoot), Kind::Basic, State::PassengerDriver, "{Forward} tells your driver to speed up, {Back} to ease off. Keep easing off and they'll stop.", kEvent, false, false, 0, "Push the left stick forward to tell your driver to speed up, pull it back to ease off. Keep easing off and they'll stop.", false, true},
		{"seat.guns", R(Ride::OnFoot), Kind::Situation, State::PassengerGuns, "Mouse wheel swaps guns.", kEvent, false, false, 0, "D-pad left or right swaps guns.", false, true},
		{"seat.thermal", R(Ride::OnFoot), Kind::Situation, State::PassengerThermal, "Tap {Ready} for thermal.", kEvent, false},
		{"seat.leave", R(Ride::OnFoot), Kind::Basic, State::Passenger, "{Activate} Get out. Leaving a moving ride hurts.", kEvent, false},
		{"seat.killcam", R(Ride::OnFoot), Kind::Situation, State::PassengerKillCam, "{Activate} Skip the kill cam. You stay in your seat.", kEvent, false, true, 0, nullptr, false, true},
		{"crusher.exit", kAnyRide, Kind::Situation, State::CrusherBed, "{Exit} Get out, empty the boot and use the crusher controls.", kEvent, false, true},
		{"industrial.drive", R(Ride::Industrial), Kind::Basic, State::OnRide, "{MoveForward} / {MoveBack} Drive. {MoveLeft} / {MoveRight} Steer.", Action::MoveForward, false},
		{"cleaner.brush", R(Ride::Industrial), Kind::Situation, State::Cleaner, "{Work} Sweeper on or off. It hoovers up small junk, up to 100 lb.", kEvent, false, true},
		{"loader.travel", R(Ride::Industrial), Kind::Situation, State::LoaderTravel, "Stop, then press {Work} to use the bucket.", kEvent, false, true},
		{"loader.boom", R(Ride::Industrial), Kind::Situation, State::LoaderWork, "{MoveForward} Raise the bucket arm. {MoveBack} Lower it. {MoveLeft} / {MoveRight} Turn the cab.", kEvent, false, true},
		{"loader.bucket", R(Ride::Industrial), Kind::Situation, State::LoaderWork, "Raise the arm a touch, then {Jump} tips the bucket and {Crouch} levels it. {Work} to drive off with the bucket where it is.", kEvent, false, true},
		{"loader.blocked", R(Ride::Industrial), Kind::Situation, State::LoaderBlocked, "Can't switch to driving just now. {Work} to carry on with the bucket.", kEvent, false, true},
		{"kit.guns", R(Ride::Car), Kind::Situation, State::KitGuns, "Hold {Aim} to swivel the guns. Press {Fire} to shoot.", Action::Fire, true, false, 0, "{WeaponToggle} Ready the guns. Hold {Aim} to swivel and press {Fire} to shoot.", false, true},
		{"kit.flames", R(Ride::Car), Kind::Situation, State::KitFlames, "Hold {Fire} to light the flame throwers. They don't reach far, so get in close.", Action::Fire, true, false, 0, "{WeaponToggle} Bring out the flame throwers, then hold {Fire}. They don't reach far, so get in close.", false, true},
		{"kit.cannon", R(Ride::Car), Kind::Situation, State::KitCannon, "Hold {Aim} to swivel the cannon. Press {Fire} to shoot, then give it time to reload.", Action::Fire, true, false, 0, "{WeaponToggle} Ready the cannon. Hold {Aim} to swivel and press {Fire} to shoot.", false, true},
		{"kit.boostfire", R(Ride::Car), Kind::Situation, State::KitBoostFire, "Some of this car's weapons go off by themselves whenever you hit {Boost}. Change which in {Menu} Garage, Customise.", Action::Boost, true, false, 0, nullptr, false, true},
		{"kit.spikes", R(Ride::Car), Kind::Situation, State::KitSpikes, "Drive the spikes into people. They get gored, lose limbs and can stay stuck on until you stop.", kEvent, false},
		{"kit.blades", R(Ride::Car), Kind::Situation, State::KitBlades, "The blades at the wheels cut down anyone you pass close by at speed. Aim to just miss.", kEvent, false},
		{"car.drive", R(Ride::Car), Kind::Basic, State::OnRide, "{MoveForward} Accelerate. {MoveBack} Brake / reverse. {MoveLeft} / {MoveRight} Steer.", Action::MoveForward, false},
		{"car.handbrake", R(Ride::Car), Kind::Comfort, State::Moving, "{Handbrake} Yank the handbrake.", Action::Handbrake, false},
		{"car.boost", R(Ride::Car), Kind::Comfort, State::Moving, "{Boost} Hit the boost.", Action::Boost, false},
		{"car.horn", R(Ride::Car), Kind::Basic, State::Moving, "{Horn} {@Horn}", Action::Horn, false},
		{"moto.horn", R(Ride::Motorbike), Kind::Basic, State::Moving, "{Horn} {@Horn}", Action::Horn, false},
		{"tank.horn", R(Ride::Tank), Kind::Basic, State::Moving, "{Horn} {@Horn}", Action::Horn, false},
		{"boat.horn", R(Ride::Boat), Kind::Basic, State::Moving, "{Horn} {@Horn}", Action::Horn, false},
		{"industrial.horn", R(Ride::Industrial), Kind::Basic, State::Moving, "{Horn} {@Horn}", Action::Horn, false},
		{"boat.drive", R(Ride::Boat), Kind::Basic, State::OnRide, "{MoveForward} / {MoveBack} Throttle and reverse. {MoveLeft} / {MoveRight} Steer.", Action::MoveForward, false},
		{"any.fuel", kAnyRide, Kind::Situation, State::FuelLow, "Running low. Carry Jerry Cans, cells or Reactor Coolant and pick Refuel on the service wheel.", kEvent, false, false, 1},
		{"any.save", kAnyRide, Kind::Comfort, State::Stopped, "Saves made while riding load you straight back in the seat.", kEvent, false},
		{"car.radio", R(Ride::Car), Kind::Comfort, State::Moving, "{RadioPower} Radio. {RadioNext} Next station.", Action::RadioPower, false},
		{"car.service", R(Ride::Car), Kind::Situation, State::AfterRide, "Stand behind the car and press {Exit} to open Service.", kEvent, false},
		{"car.hitch", R(Ride::Car), Kind::Situation, State::TrailerNear, "Reverse towards the trailer to hitch it.", kEvent, false, true},
		{"car.unhitch", R(Ride::Car), Kind::Situation, State::TrailerHitched, "Stop and hop out. Open Service behind the car and pick Unhitch Trailer.", kEvent, false, true},
		{"car.flat", R(Ride::Car), Kind::Situation, State::TyreFlat, "Flat tyre, so the steering's pulling to one side. Pull over and hop out to fix it.", kEvent, false, true},
		{"moto.drive", R(Ride::Motorbike), Kind::Basic, State::OnRide, "{MoveForward} Accelerate. {MoveBack} Brake / reverse. {MoveLeft} / {MoveRight} Lean.", Action::MoveForward, false},
		{"moto.wheelie", R(Ride::Motorbike), Kind::Trick, State::Moving, "On the throttle, hold {Jump} to pull a wheelie.", kEvent, false},
		{"moto.stoppie", R(Ride::Motorbike), Kind::Trick, State::Moving, "Off the throttle at speed, tap {MoveBack} then quickly hold it for a stoppie.", kEvent, false},
		{"moto.burnout", R(Ride::Motorbike), Kind::Trick, State::Stopped, "While stopped, hold {MoveForward} + {Handbrake} to do a burnout.", kEvent, false},
		{"moto.boost", R(Ride::Motorbike), Kind::Comfort, State::Moving, "{Boost} Hit the boost.", Action::Boost, false},
		{"moto.pitch", R(Ride::Motorbike), Kind::Situation, State::InAir, "In the air, {AirLeanForward} tips the nose down. {AirLeanBack} lifts it.", Action::AirLeanForward, true},
		{"moto.whip", R(Ride::Motorbike), Kind::Trick, State::WhipAir, "In the air, {MoveLeft} / {MoveRight} whip the tail out. Straighten up before you land.", kEvent, false},
		{"bike.sprint", R(Ride::Bicycle), Kind::Basic, State::Moving, "{Boost} Sprint. Uses AP.", Action::Boost, false},
		{"bike.wheelie", R(Ride::Bicycle), Kind::Trick, State::Moving, "Hold {Jump} to do a wheelie.", kEvent, false},
		{"bike.hop", R(Ride::Bicycle), Kind::Trick, State::Moving, "Get rolling, then {Boost} + {Jump} for a bunny hop.", kEvent, false},
		{"bike.bell", R(Ride::Bicycle), Kind::Comfort, State::Moving, "{Horn} Bell", Action::Horn, false},
		{"deck.kick", R(Ride::Skateboard), Kind::Basic, State::OnRide, "{MoveForward} Kick. {MoveBack} Foot brake.", Action::MoveForward, false},
		{"deck.ollie", R(Ride::Skateboard), Kind::Trick, State::Moving, "Hold {Jump} to wind up an ollie, release to pop. A longer hold pops higher.", kEvent, false},
		{"deck.kickflip", R(Ride::Skateboard), Kind::Trick, State::Moving, "Hold {MoveForward} as you let go of {Jump} to kickflip. Let go of {MoveForward} first and it's just a jump.", kEvent, false},
		{"deck.grind", R(Ride::Skateboard), Kind::Trick, State::RailsNear, "Hop onto a rail or the steel edge of a ledge to grind it. Come in fast, a slow board stops. {Jump} hops off.", kEvent, false},
		{"deck.pump", R(Ride::Skateboard), Kind::Trick, State::Moving, "Hold {Jump} as you ride up the curve of a ramp to gain speed. Release at the top to jump out.", kEvent, false},
		{"deck.spin", R(Ride::Skateboard), Kind::Trick, State::Moving, "In the air, hold {MoveLeft} or {MoveRight} to spin the board. Half a turn or more scores.", kEvent, false},
		{"deck.grab", R(Ride::Skateboard), Kind::Trick, State::Moving, "In the air, hold {Handbrake} to grab the board. No grabbing mid-kickflip, so jump without {MoveForward}.", kEvent, false},
		{"deck.manual", R(Ride::Skateboard), Kind::Trick, State::Moving, "Hold {Handbrake} to balance on the rear wheels. Hold too long and you fall.", kEvent, false},
		{"deck.turnround", R(Ride::Skateboard), Kind::Trick, State::Moving, "As you stall going up a ramp, hold {MoveLeft} or {MoveRight} to kickturn. Leave steering centered to roll back down.", kEvent, false},
		{"deck.combo", R(Ride::Skateboard), Kind::Trick, State::Moving, "String tricks together and the score multiplies. Fall off and you lose the lot.", kEvent, false},
		{"hop.drive", R(Ride::Hopper), Kind::Basic, State::OnRide, "{MoveForward} Bounce. {MoveLeft} / {MoveRight} Steer.", Action::MoveForward, false},
		{"hop.charge", R(Ride::Hopper), Kind::Trick, State::Moving, "Hold {Jump} to charge a jump. Release to jump.", kEvent, false},
		{"horse.ghoul", R(Ride::Horse), Kind::Situation, State::GhoulHorse, "Ghoul horses never spook and take more punishment than living ones. Most aren't the quickest.", kEvent, false, false, 1},
		{"horse.ride", R(Ride::Horse), Kind::Basic, State::OnRide, "{MoveForward} Go. {MoveBack} Slow down / reverse. {MoveLeft} / {MoveRight} Steer.", Action::MoveForward, false},
		{"horse.viewsteer", R(Ride::Horse), Kind::Basic, State::ViewSteer, "Your {mount} goes where you look. Hold {FreeLook} to look about without turning. Not keen? Switch off Mount view steering in {Menu} Settings, Mounts, then APPLY.", Action::FreeLook, false},
		{"horse.gait", R(Ride::Horse), Kind::Basic, State::OnRide, "Tap {Boost} to go up a pace. Let go of {MoveForward} and tap {MoveBack} to drop one.", Action::Boost, false, false, 0, nullptr, false, false, kNeedGaitLadder},
		{"horse.pace", R(Ride::Horse), Kind::Situation, State::GaitChanged, "Ease off {MoveForward} and tap {MoveBack} to slow your {mount}. Hold it to stop.", Action::MoveBack, false, false, 0, nullptr, false, false, kNeedGaitLadder},
		{"horse.tired", R(Ride::Horse), Kind::Situation, State::HorseTired, "Your {mount} is blown. Let go of {Boost} and {MoveForward}, then tap {MoveBack} to slow down and let it get its wind back.", Action::MoveBack, false},
		{"horse.door", R(Ride::Horse), Kind::Situation, State::NearDoor, "Face the door and press {Exit} to ride through.", kEvent, false},
		{"horse.weapon", R(Ride::Horse), Kind::Situation, State::WeaponOut, "Weapon drawn: {MoveLeft} / {MoveRight} steer. Use the mouse to aim.", kEvent, false, false, 0, "Weapon drawn: left stick steers. Right stick aims."},
		{"horse.stop", R(Ride::Horse), Kind::Comfort, State::Moving, "{Handbrake} Stop", Action::Handbrake, false},
		{"horse.pat", R(Ride::Horse), Kind::Trick, State::OnRide, "{HorseCare} Give your {mount} a pat to settle it.", Action::HorseCare, false, false, 0, nullptr, false, false, kNeedCare},
		{"horse.sprint", R(Ride::Horse), Kind::Comfort, State::Moving, "Hold {Boost} to sprint.", kEvent, false},
		{"horse.backup", R(Ride::Horse), Kind::Comfort, State::Halted, "While stopped, hold {MoveBack} to back up.", Action::MoveBack, true},
		{"horse.jump", R(Ride::Horse), Kind::Comfort, State::Moving, "{Jump} Jump", Action::Jump, false, false, 0, nullptr, false, false, kNeedJump},
		{"horse.look", R(Ride::Horse), Kind::Comfort, State::Stopped, "Hold {FreeLook} to look around.", Action::FreeLook, false},
		{"horse.rear", R(Ride::Horse), Kind::Trick, State::Stopped, "While stopped, press {Boost} + {MoveBack} to rear up.", kEvent, false, false, 0, nullptr, false, false, kNeedRear},
		{"horse.kick", R(Ride::Horse), Kind::Trick, State::Fighting, "{Horn} Kick, at a walk or standing. {MoveForward} strikes in front, {MoveLeft} / {MoveRight} kick out behind on that side.", kEvent, false, false, 0, nullptr, false, false, kNeedKick, kNeedHornClip},
		{"mount.horn", R(Ride::Horse), Kind::Trick, State::Fighting, "{Horn} {@Horn}, at a walk or standing.", kEvent, false, false, 0, nullptr, false, false, kNeedHornClip},
		{"horse.tether", R(Ride::Horse), Kind::Situation, State::NearPost, "Near the post, press {Exit} to tether your {mount}.", kEvent, false},
		{"horse.feed", R(Ride::Horse), Kind::Situation, State::FeedRail, "Livestock Feed lies by this rail. Pick it up, then hold {Activate} on your {mount} and pick Feed.", kEvent, false},
		{"horse.bond", R(Ride::Horse), Kind::Comfort, State::AfterRide, "Ride, pat and feed your {mount} to build its bond.", kEvent, false, false, 0, nullptr, false, false, kNeedBond | kNeedCare},
		{"mount.bond", R(Ride::Horse), Kind::Comfort, State::AfterRide, "Feed your {mount} to build its bond.", kEvent, false, false, 0, nullptr, false, false, kNeedBond, kNeedCare},
		{"horse.stable", R(Ride::Horse), Kind::Situation, State::UnstabledHorse, "Want this {mount} to come when you whistle? While you're on it, open {Menu} and pick Add ridden mount.", kEvent, false},
		{"horse.name", R(Ride::Horse), Kind::Situation, State::HorseUnnamed, "Your {mount} knows you now. Open {Menu}, choose Mounts, then Rename to give it a name.", kEvent, false, false, 3, nullptr, true},
		{"horse.harness", R(Ride::Horse), Kind::Situation, State::TrailerNear, "Back your {mount} in between the two poles on the front of the cart to hitch it up.", kEvent, false, true},
		{"horse.unharness", R(Ride::Horse), Kind::Situation, State::TrailerHitched, "Dismount. Face your {mount}, hold {Exit}, then choose Unharness Cart.", kEvent, false, true},
		{"hover.drive", R(Ride::Hoverbike), Kind::Basic, State::OnRide, "{MoveForward} Accelerate. {MoveBack} Brake / reverse. {MoveLeft} / {MoveRight} Steer.", Action::MoveForward, false},
		{"hover.repulsor", R(Ride::Hoverbike), Kind::Trick, State::Moving, "{Horn} Shove nearby people and creatures away. They won't thank you for it.", kEvent, false},
		{"hover.hop", R(Ride::Hoverbike), Kind::Comfort, State::Moving, "{Jump} Hop", Action::Jump, false},
		{"hover.dodge", R(Ride::Hoverbike), Kind::Trick, State::Moving, "Double-tap {MoveLeft} or {MoveRight} to dodge sideways.", kEvent, false, false, 0, "Flick the left stick left or right twice to dodge."},
		{"hover.boost", R(Ride::Hoverbike), Kind::Comfort, State::Moving, "{Boost} Hit the boost.", Action::Boost, false},
		{"tank.drive", R(Ride::Tank), Kind::Basic, State::OnRide, "{MoveForward} / {MoveBack} Move. {MoveLeft} / {MoveRight} Turn.", Action::MoveForward, false, false, 0, "Left stick up / down: move. Left / right: turn."},
		{"tank.gun", R(Ride::Tank), Kind::Basic, State::OnRide, "Look towards your target to aim the turret. {Fire} Fire the main gun.", Action::Fire, false},
		{"tank.periscope", R(Ride::Tank), Kind::Situation, State::Periscope, "The periscope only turns so far. Tap {Camera} to look from outside.", Action::Camera, true},
		{"tank.sight", R(Ride::Tank), Kind::Basic, State::SightReady, "Hold {Aim} to use the gunner's sight.", Action::Aim, true},
		{"tank.gunner", R(Ride::Tank), Kind::Situation, State::GunnerSight, "The turret follows your aim. The ring fills up as the gun reloads. {Fire} Fire.", Action::Fire, true},
		{"tank.missiles", R(Ride::Tank), Kind::Trick, State::Moving, "{Payload} Guided missiles", Action::Payload, false},
		{"tank.handbrake", R(Ride::Tank), Kind::Comfort, State::Moving, "{Handbrake} Brake", Action::Handbrake, false},
		{"tank.map", R(Ride::Tank), Kind::Comfort, State::Moving, "{Map} Map", Action::Map, false},
		{"vb.climb", R(Ride::Vertibird), Kind::Basic, State::OnRide, "Hold {Jump} to climb.", Action::Jump, false},
		{"vb.descend", R(Ride::Vertibird), Kind::Basic, State::InAir, "Hold {Crouch} to descend.", Action::Crouch, false},
		{"vb.gear", R(Ride::Vertibird), Kind::Comfort, State::InAir, "{LandingGear} Landing gear up, down or automatic.", Action::LandingGear, false},
		{"vb.gun", R(Ride::Vertibird), Kind::Comfort, State::Fighting, "{Fire} Fire the nose gun.", Action::Fire, false},
		{"vb.payload", R(Ride::Vertibird), Kind::Trick, State::InAir, "{Payload} Fire whatever you've loaded: missiles, rockets or the nuke.", Action::Payload, false},
		{"vb.map", R(Ride::Vertibird), Kind::Comfort, State::InAir, "{Map} Map", Action::Map, false},
		{"glider.launch", R(Ride::Glider), Kind::Basic, State::OnRide, "Hold {Jump} to launch or climb. Circle in rising air for extra lift.", Action::Jump, false},
		{"glider.brake", R(Ride::Glider), Kind::Basic, State::InAir, "Hold {Crouch} for the air brake. Pull back gently to land.", Action::Crouch, false},
		{"balloon.burner", R(Ride::Balloon), Kind::Basic, State::OnRide, "Hold {Jump} to heat the balloon and climb. Heat takes time to build.", Action::Jump, false},
		{"balloon.fuel", R(Ride::Balloon), Kind::Basic, State::OnRide, "The burner runs on Flamer Fuel. Top it up from Service, round the back of the basket.", kEvent, false},
		{"balloon.vent", R(Ride::Balloon), Kind::Basic, State::InAir, "Hold {Crouch} to release hot air and descend.", Action::Crouch, false},
		{"balloon.turn", R(Ride::Balloon), Kind::Basic, State::InAir, "{MoveLeft} / {MoveRight} Turn the basket slowly.", kEvent, false, false, 0, "Left stick left / right: turn the basket slowly."},
		{"balloon.creep", R(Ride::Balloon), Kind::Basic, State::InAir, "{MoveForward} / {MoveBack} Move slowly forward or backward.", kEvent, false, false, 0, "Left stick up / down: move slowly forward or backward."},
		{"balloon.wind", R(Ride::Balloon), Kind::Comfort, State::InAir, "Wind is stronger higher up. Fly low for more control.", kEvent, false},
		{"balloon.streamer", R(Ride::Balloon), Kind::Comfort, State::InAir, "Watch the ribbon on the basket to see which way the wind is blowing past you.", kEvent, false},
		{"balloon.land", R(Ride::Balloon), Kind::Comfort, State::InAir, "Start coming down early with {Crouch}. Let go near the ground and the burner will catch you if you're dropping too fast.", kEvent, false},
		{"balloon.jump", R(Ride::Balloon), Kind::Comfort, State::InAir, "{Exit} Jump out. You have a parachute.", Action::Exit, true},
		{"plane.look.cockpit", R(Ride::Plane), Kind::Situation, State::Cockpit, "Hold {Aim} and move the mouse to look around the cockpit.", Action::Aim, true, false, 1, "Use the right stick to look around the cockpit."},
		{"plane.look.boarding", R(Ride::Plane), Kind::Basic, State::OnRide, "Hold {Aim} to look around freely.", Action::Aim, true, false, 1, "Use the right stick to look around freely."},
		{"plane.throttle", R(Ride::Plane), Kind::Basic, State::OnRide, "{MoveForward} Throttle up. {MoveBack} Brake.", Action::MoveForward, false},
		{"plane.fly", R(Ride::Plane), Kind::Basic, State::Moving, "Use {Pitch} to pitch and bank. {RudderLeft} / {RudderRight} Rudder.", Action::RudderLeft, false},
		{"plane.gear", R(Ride::Plane), Kind::Basic, State::InAir, "{LandingGear} Raise or lower the landing gear.", Action::LandingGear, false},
		{"plane.cruise", R(Ride::Plane), Kind::Comfort, State::InAir, "{Cruise} Keep flying at this height and direction. Press again to take control.", Action::Cruise, false},
		{"plane.map", R(Ride::Plane), Kind::Comfort, State::InAir, "{Map} Map", Action::Map, false},
		{"plane.reload", R(Ride::Plane), Kind::Situation, State::Stopped, "{Payload} Load the mini-nukes you're carrying into the rack. It takes 12.", Action::Payload, true},
		{"plane.bomb", R(Ride::Plane), Kind::Trick, State::InAir, "{Payload} Drop bomb", Action::Payload, false},
		{"plane.stunts", R(Ride::Plane), Kind::Trick, State::InAir, "Double-tap {MoveForward} to loop, {MoveBack} for an Immelmann, {MoveLeft} / {MoveRight} to barrel roll.", kEvent, false, false, 0, "Hold the left stick left or right to roll. Pull back at speed to loop."},
		{"air.bailout", kAircraft, Kind::Situation, State::Bailout, "{Exit} Bail out with a parachute.", kEvent, false, true},
		{"air.missile", kAircraft, Kind::Situation, State::MissileInbound, "Incoming missile! {Flare} Deploy flares.", kEvent, false, true},
		{"air.misscam", kAircraft, Kind::Situation, State::MissileCamera, "{Jump} Skip the missile camera", kEvent, false, true},
		{"air.lead", kAircraft, Kind::Situation, State::GunLead, "Put the gun crosshair on the small circle. Guided missiles go for whatever's in the bracket.", kEvent, false},
		{"chute.deploy", R(Ride::Parachute), Kind::Situation, State::OnRide, "{Exit} Deploy parachute.", Action::Exit, false},
		{"chute.flare", R(Ride::Parachute), Kind::Situation, State::UnderCanopy, "Hold {MoveBack} near the ground to slow your landing.", kEvent, false, false, 0, "Hold the left stick back near the ground to slow your landing."},
		{"race.kick", kRacing, Kind::Situation, State::InRace, "{Kick} Kick a rival. {MoveLeft} / {MoveRight} Choose a side.", Action::Kick, false, false, 0, "{Kick} Kick a rival. Tilt the left stick left / right to choose a side."},
		{"race.dynamite", kRacing, Kind::Situation, State::InRace, "Grab dynamite on the course, then hold {Throw} and let go to chuck it.", Action::Throw, false},
		{"race.fuel", kCarRace, Kind::Situation, State::InRace, "No refuelling mid-race. Run dry and it's a DNF.", kEvent, false},
		{"race.slipstream", kCarRace, Kind::Basic, State::InRace, "Tuck in behind a rival to slipstream. The small bar shows how much you're getting.", kEvent, false},
		{"race.card", kRacing, Kind::Comfort, State::InRace, "Press {Menu} mid-race for the race card: restart, retire or go home. The race pauses while it's up.", kEvent, false},
		{"any.camera", kAnyRide, Kind::Basic, State::OnRide, "Tap {Camera} to change camera.", Action::Camera, false},
		{"chute.camera", R(Ride::Parachute), Kind::Basic, State::UnderCanopy, "Tap {Camera} to change camera.", Action::Camera, false},
		{"any.exit", kAnyRide, Kind::Basic, State::Stopped, "{Exit} {@Exit}", Action::Exit, false},
		{"any.lookback", kAnyRide, Kind::Comfort, State::Fighting, "Hold {LookBack} to look behind you.", Action::LookBack, false},
		{"any.menu", kAnyRide, Kind::Comfort, State::AfterRide, "{Menu} Drivables menu: settings, controls and races", kEvent, false},
		{"any.garage", kAnyRide, Kind::Comfort, State::AfterRide, "Lost your ride? {Menu} Garage fetches anything you own, or marks it with Locate if it's still out there.", kEvent, false},
	};
	constexpr unsigned kHintCount = sizeof(kHints) / sizeof(kHints[0]);

	inline const char* Text(const Hint& hint, bool pad)
	{
		return pad && hint.padText ? hint.padText : hint.text;
	}

	inline int Find(const char* id)
	{
		for (unsigned i = 0; i < kHintCount; i++) if (!strcmp(kHints[i].id, id)) return (int)i;
		return -1;
	}

	inline Action ActionNamed(const char* name, size_t length)
	{
		for (unsigned i = 0; i < RideControls::kActionCount; i++)
			if (strlen(RideControls::kActionNames[i]) == length && !strncmp(RideControls::kActionNames[i], name, length))
				return (Action)i;
		return Action::Count;
	}

	//every action a card names, so a card never shows for a ride or profile without it
	inline uint64_t TextActions(const char* text)
	{
		uint64_t mask = 0;
		for (const char* open = strchr(text, '{'); open; open = strchr(open + 1, '{')) {
			const char* name = open + 1 + (open[1] == '@');
			const char* close = strchr(name, '}');
			if (!close) break;
			Action action = ActionNamed(name, (size_t)(close - name));
			if (action != Action::Count) mask |= 1ull << (unsigned)action;
		}
		return mask;
	}

	inline const char* PadLabel(Ride ride, Action action, uint8_t code)
	{
		using namespace RideControls;
		if (IsMove(action)) {
			if (action == Action::AirLeanForward) return "LEFT STICK UP";
			if (action == Action::AirLeanBack) return "LEFT STICK DOWN";
			bool triggers = TriggersDrive(ride);
			if (triggers && action == Action::MoveForward) return "RT";
			if (triggers && action == Action::MoveBack) return "LT";
			static const char* const directions[] = {"LEFT STICK UP", "LEFT STICK DOWN", "LEFT STICK LEFT", "LEFT STICK RIGHT"};
			return directions[(unsigned)action];
		}
		switch (code) {
		case kPadNone: return nullptr;
		case kPadLSUp: return "LEFT STICK UP";
		case kPadLSDown: return "LEFT STICK DOWN";
		case kPadLSLeft: return "LEFT STICK LEFT";
		case kPadLSRight: return "LEFT STICK RIGHT";
		default: return PadButtonLabel(code);
		}
	}

	inline uint64_t PadReachable(Ride ride, const uint8_t (&codes)[RideControls::kActionCount])
	{
		uint64_t mask = 0;
		for (unsigned i = 0; i < RideControls::kActionCount; i++)
			if (PadLabel(ride, (Action)i, codes[i])) mask |= 1ull << i;
		return mask;
	}

	struct Settings
	{
		float cardSeconds = 8.0f;
		unsigned maxShows = 2;
		bool repeatCards = true;
	};

	inline float CardSeconds(const Hint& hint, const Settings& settings)
	{
		float limit = hint.kind == Kind::Situation ? 5.0f : 8.0f;
		return settings.cardSeconds < limit ? settings.cardSeconds : limit;
	}

	inline bool FuelLow(float fraction, float previous)
	{
		//a partial refill can leave the tank below a quarter
		return fraction < 0.25f && fraction <= previous;
	}

	constexpr float kSettleSeconds = 3.0f;
	constexpr float kGapSeconds = 1.5f;
	constexpr float kTickSeconds = 1.0f;
	constexpr float kFadeSeconds = 0.3f;
	//a repeating card is an alert: it lives while its state holds, at least this long, in its own stacked slot
	constexpr unsigned kAlertSlots = 2;

	enum class HintMode : int8_t { Unasked = -1, Off = 0, On = 1 };

	struct Progress
	{
		HintMode mode = HintMode::Unasked;
		bool learned[kHintCount] = {};
		uint8_t shown[kHintCount] = {};
	};

	struct Frame
	{
		Ride ride = Ride::OnFoot;
		Ride lastRide = Ride::OnFoot;
		uint64_t states = 0;
		bool calm = false;
		bool feedback = false;
		bool nuclearRack = false;
		bool pad = false, aerobatics = false;
		uint64_t available = 0, kitAvailable = 0;
		uint8_t mountAbilities = 0;
		bool pressed[RideControls::kActionCount] = {};
	};

	struct Runtime
	{
		int card = -1;
		float age = 0;
		bool ticked = false;
		float tickAge = 0;
		float gap = 0;
		float settle = 0;
		Ride ride = Ride::Count;
		bool shownThisRide[kHintCount] = {};
		uint64_t needs[2][kHintCount] = {};
		bool prepared = false;
		float alertAge[kHintCount] = {};
	};

	inline bool ScopeMatches(uint8_t scope, Ride ride, uint64_t states)
	{
		if (scope == kRacing) return (states & Bit(State::InRace)) != 0;
		if (scope == kCarRace) return (states & Bit(State::InRace)) != 0 && ride == Ride::Car;
		if (scope == kAnyRide) return ride != Ride::OnFoot && ride != Ride::Parachute;
		if (scope == kAircraft) return ride == Ride::Plane || ride == Ride::Vertibird || ride == Ride::Balloon;
		return scope == (uint8_t)ride;
	}

	inline bool MountMatches(const Hint& hint, uint8_t abilities)
	{
		return !(hint.mount & ~abilities) && !(hint.lacks & abilities);
	}

	//an after-ride hint belongs to the ride just left, and only ever shows on foot
	inline bool HintMatches(const Hint& hint, const Frame& frame)
	{
		if (hint.state == State::Stopped && hint.learn == Action::Exit && (frame.states & Bit(State::CrusherBed))) return false;
		if ((hint.state == State::Cockpit || hint.state == State::FuelLow) && !(frame.states & Bit(hint.state))) return false;
		if (!MountMatches(hint, frame.mountAbilities)) return false;
		if (!std::strcmp(hint.id, "plane.stunts") && !frame.aerobatics) return false;
		if (!std::strcmp(hint.id, "plane.reload")
			&& (!frame.nuclearRack || (frame.states & Bit(State::InAir)))) return false;
		if (hint.state == State::AfterRide)
			return frame.ride == Ride::OnFoot && ScopeMatches(hint.scope, frame.lastRide, frame.states);
		if (hint.scope == R(Ride::Industrial) && hint.state == State::OnRide
			&& !(frame.states & (Bit(State::Cleaner) | Bit(State::LoaderTravel)))) return false;
		return ScopeMatches(hint.scope, frame.ride, frame.states);
	}

	inline bool KitBindings(State state)
	{
		return state == State::KitGuns || state == State::KitFlames || state == State::KitCannon;
	}

	inline bool Available(const Runtime& runtime, const Frame& frame, unsigned i)
	{
		uint64_t needs = runtime.prepared ? runtime.needs[frame.pad][i] : TextActions(Text(kHints[i], frame.pad));
		uint64_t available = frame.pad && KitBindings(kHints[i].state) ? frame.kitAvailable : frame.available;
		return (needs & ~available) == 0;
	}

	inline bool Eligible(const Runtime& runtime, const Progress& progress, const Settings& settings,
		const Frame& frame, unsigned i)
	{
		const Hint& hint = kHints[i];
		if (hint.repeat) { if (!settings.repeatCards) return false; }
		else if (progress.learned[i] || progress.shown[i] >= (hint.maxShows ? hint.maxShows : settings.maxShows) || runtime.shownThisRide[i]) return false;
		if (!HintMatches(hint, frame) || !(frame.states & Bit(hint.state))) return false;
		if (hint.keyboard && frame.pad) return false;
		bool inRace = (frame.states & Bit(State::InRace)) != 0;
		if (inRace != (hint.scope == kRacing || hint.scope == kCarRace) && !hint.repeat) return false;
		bool combat = hint.state == State::Fighting || hint.state == State::WeaponOut
			|| hint.state == State::MissileCamera || hint.state == State::Bailout || hint.repeat;
		if (!combat && (frame.states & Bit(State::Fighting))) return false;
		return Available(runtime, frame, i);
	}

	inline int Pick(const Runtime& runtime, const Progress& progress, const Settings& settings, const Frame& frame, bool tips)
	{
		int basic = -1, other = -1;
		for (unsigned i = 0; i < kHintCount; i++) {
			if (kHints[i].repeat || (!tips && !kHints[i].always) || !Eligible(runtime, progress, settings, frame, i)) continue;
			if (kHints[i].kind == Kind::Situation) return (int)i;
			if (kHints[i].kind == Kind::Basic) { if (basic < 0) basic = (int)i; }
			else if (other < 0) other = (int)i;
		}
		return basic >= 0 ? basic : other;
	}

	struct Output
	{
		int card = -1;
		float alpha = 0;
		bool ticked = false;
		bool dirty = false;
		bool learnedNow = false;
		int alerts[kAlertSlots] = { -1, -1 };
		float alertAlpha[kAlertSlots] = {};
		unsigned alertCount = 0;
	};

	inline bool MarkLearned(Progress& progress, Runtime& runtime, unsigned index)
	{
		if (index >= kHintCount || progress.learned[index]) return false;
		progress.learned[index] = true;
		if (runtime.card == (int)index && !runtime.ticked) {
			runtime.ticked = true;
			runtime.tickAge = 0;
		}
		return true;
	}

	struct GuideCard {
		unsigned guide;
		const char* id;
	};

	//saved iHorseGuides bits, HorseIntroductionPolicy::Guide holds the same values
	constexpr GuideCard kHorseGuideCards[] = {
		{1, "horse.viewsteer"},
		{2, "horse.stable"},
		{4, "horse.commands"},
	};

	inline bool LearnHorseGuides(Progress& progress, Runtime& runtime, unsigned guides)
	{
		bool changed = false;
		for (const GuideCard& card : kHorseGuideCards) {
			int index = (guides & card.guide) ? Find(card.id) : -1;
			if (index >= 0 && MarkLearned(progress, runtime, (unsigned)index)) changed = true;
		}
		return changed;
	}

	inline bool TimedAlert(State state)
	{
		return state == State::TrailerNear || state == State::TrailerHitched || state == State::TyreFlat
			|| state == State::Cleaner || state == State::LoaderTravel;
	}

	inline bool PriorityAlert(State state)
	{
		return state == State::TyreFlat || state == State::CrusherBed || state == State::LoaderBlocked
			|| state == State::Bailout || state == State::MissileInbound;
	}

	inline void Alerts(Runtime& runtime, const Progress& progress, const Settings& settings, const Frame& frame, float dt, Output& out)
	{
		unsigned priority = 0;
		for (unsigned i = 0; i < kHintCount; ++i) {
			const Hint& hint = kHints[i];
			if (!hint.repeat) continue;
			if (!(frame.states & Bit(hint.state)) || !HintMatches(hint, frame)) {
				runtime.alertAge[i] = 0;
				continue;
			}
			bool urgent = PriorityAlert(hint.state);
			if (!frame.calm || !settings.repeatCards || (progress.mode != HintMode::On && !hint.always)
				|| (progress.learned[i] && hint.state != State::Bailout) || !Available(runtime, frame, i) || (!urgent && frame.feedback)) continue;
			if (TimedAlert(hint.state) && runtime.alertAge[i] >= CardSeconds(hint, settings)) continue;
			//insert urgent notices before instructions, keeping catalogue order within each group
			unsigned slot = urgent ? priority : out.alertCount;
			if (slot >= kAlertSlots) continue;
			if (out.alertCount < kAlertSlots) ++out.alertCount;
			for (unsigned j = out.alertCount - 1; j > slot; --j) out.alerts[j] = out.alerts[j - 1];
			out.alerts[slot] = (int)i;
			if (urgent) ++priority;
		}
		//only age instructions that made it onto the HUD
		for (unsigned slot = 0; slot < out.alertCount; ++slot) {
			int i = out.alerts[slot];
			float& age = runtime.alertAge[i];
			age += dt;
			float alpha = age / kFadeSeconds;
			if (TimedAlert(kHints[i].state)) {
				float fade = (CardSeconds(kHints[i], settings) - age) / kFadeSeconds;
				if (fade < alpha) alpha = fade;
			}
			out.alertAlpha[slot] = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
		}
	}

	inline Output Update(Runtime& runtime, Progress& progress, const Settings& settings,
		const Frame& frame, float dt)
	{
		Output out;
		if (!runtime.prepared) {
			for (unsigned i = 0; i < kHintCount; i++) {
				runtime.needs[0][i] = TextActions(Text(kHints[i], false));
				runtime.needs[1][i] = TextActions(Text(kHints[i], true));
			}
			runtime.prepared = true;
		}
		if (frame.ride != runtime.ride) {
			runtime.ride = frame.ride;
			runtime.settle = 0;
			memset(runtime.shownThisRide, 0, sizeof(runtime.shownThisRide));
			memset(runtime.alertAge, 0, sizeof(runtime.alertAge));
			if (runtime.card >= 0 && !runtime.ticked && !HintMatches(kHints[runtime.card], frame)) runtime.card = -1;
		}
		runtime.settle += dt;

		for (unsigned i = 0; i < kHintCount; i++) {
			const Hint& hint = kHints[i];
			if (hint.learn == kEvent || progress.learned[i] || !frame.pressed[(unsigned)hint.learn]) continue;
			if (!HintMatches(hint, frame)) continue;
			if (hint.learnInState && !(frame.states & Bit(hint.state))) continue;
			if (MarkLearned(progress, runtime, i)) out.dirty = out.learnedNow = true;
		}

		Alerts(runtime, progress, settings, frame, dt, out);
		bool covered = frame.feedback || out.alertCount != 0;
		if (runtime.card >= 0) {
			const Hint& hint = kHints[runtime.card];
			bool expired = !runtime.ticked && hint.state != State::OnRide && hint.state != State::Moving
				&& !(frame.states & Bit(hint.state));
			if (expired || !Available(runtime, frame, runtime.card) || !HintMatches(hint, frame)) {
				runtime.card = -1;
				runtime.gap = kGapSeconds;
			} else if (runtime.ticked) {
				runtime.tickAge += dt;
				if (runtime.tickAge >= kTickSeconds) { runtime.card = -1; runtime.gap = kGapSeconds; }
			} else {
				if (!covered) runtime.age += dt;
				bool keep = frame.calm && runtime.age < CardSeconds(hint, settings);
				if (!keep) { runtime.card = -1; runtime.gap = kGapSeconds; }
			}
		}
		else if (runtime.gap > 0) runtime.gap -= dt;

		if (!covered && runtime.card < 0 && runtime.gap <= 0 && frame.calm && runtime.settle >= kSettleSeconds) {
			int next = Pick(runtime, progress, settings, frame, progress.mode == HintMode::On);
			if (next >= 0) {
				runtime.card = next;
				runtime.age = 0;
				runtime.ticked = false;
				runtime.tickAge = 0;
				runtime.shownThisRide[next] = true;
				if (progress.shown[next] < 255) progress.shown[next]++;
				out.dirty = true;
			}
		}

		if (covered) return out;
		out.card = runtime.card;
		out.ticked = runtime.ticked;
		if (runtime.card >= 0) {
			float in = runtime.age / kFadeSeconds;
			float remaining = runtime.ticked ? kTickSeconds - runtime.tickAge : CardSeconds(kHints[runtime.card], settings) - runtime.age;
			float outFade = remaining / kFadeSeconds;
			float alpha = in < outFade ? in : outFade;
			out.alpha = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
		}
		return out;
	}

	inline std::string SaveLearned(const Progress& progress)
	{
		std::string out;
		for (unsigned i = 0; i < kHintCount; i++)
			if (progress.learned[i]) { if (!out.empty()) out += ','; out += kHints[i].id; }
		return out;
	}

	inline std::string SaveShown(const Progress& progress)
	{
		std::string out;
		char item[64];
		for (unsigned i = 0; i < kHintCount; i++)
			if (progress.shown[i]) {
				snprintf(item, sizeof(item), "%s%s:%u", out.empty() ? "" : ",", kHints[i].id, progress.shown[i]);
				out += item;
			}
		return out;
	}

	//unknown ids from an older or newer table are skipped
	inline void LoadLists(Progress& progress, const char* learned, const char* shown)
	{
		std::string list = learned ? learned : "";
		size_t start = 0;
		while (start <= list.size()) {
			size_t end = list.find(',', start);
			if (end == std::string::npos) end = list.size();
			std::string id = list.substr(start, end - start);
			int index = id.empty() ? -1 : Find(id.c_str());
			if (index >= 0) progress.learned[index] = true;
			start = end + 1;
		}
		list = shown ? shown : "";
		start = 0;
		while (start <= list.size()) {
			size_t end = list.find(',', start);
			if (end == std::string::npos) end = list.size();
			std::string item = list.substr(start, end - start);
			size_t colon = item.find(':');
			if (colon != std::string::npos) {
				int index = Find(item.substr(0, colon).c_str());
				unsigned count = (unsigned)strtoul(item.c_str() + colon + 1, nullptr, 10);
				if (index >= 0) progress.shown[index] = (uint8_t)(count > 255 ? 255 : count);
			}
			start = end + 1;
		}
	}
}
