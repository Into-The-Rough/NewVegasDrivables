#!/usr/bin/env python3
"""Author the loading screens: one LSCR per tip, each on its vehicle's studio art, laid out as vanilla's (EDID, ICON, DESC, WMI1 StandardLoadingTip).

usage: python3 tools/add_loading_screens.py
writes the manifest and dist/New Vegas Drivables.esm.
"""
import hashlib
import json
from pathlib import Path

from make_esp import build_esp, write_atomic, update_metadata, manifest_records, manifest_blob_records, DEFAULT_DIST

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
TEXTURES = ROOT / "mod/textures/interface/loading/drivables"
TEXTURE_PREFIX = "interface\\loading\\drivables\\"
FIRST_FORM = 0x01002000
#FalloutNV.esm StandardLoadingTip, the type every vanilla LSCR names
LOADING_TIP_TYPE = 0x00166D58
GROUP_HEADER = "4c534352000000000000000000000000"

SCREENS = (
	("Buggy01", "buggy", "Hold the Drivables Boost key (set in the F10 menu) for a burst of speed. The charge refills when you let go, and boosting burns fuel half as fast again, so keep a jerry can handy."),
	("Buggy02", "buggy", "Companions in a car draw their own guns and fight from the seat. In a closed car they shoot their window out first, in the open-topped Buggy they just get on with it. Enemies shoot back either way."),
	("Buggy04", "buggy", "Big jumps, takeoffs and new records get a short music sting. If the fanfare gets old, Stingers can be switched off in the F10 menu."),
	("Hotrod01", "hotrod", "Stand behind a parked car and Activate for Service: refuel from a jerry can, repair with Car Repair Tools, or open the storage. The Hotrod's boot takes 250 lb."),
	("Hotrod02", "hotrod", "Start a race on foot and they'll lend you a car for it. The Hotrod is the default loan, and quicker off the line than Old Rusty."),
	("Hotrod03", "hotrod", "In a car race, tuck in close behind a moving rival to cut through less air. The HUD bar shows how much slipstream you're getting. The other racers know this trick too."),
	("RustyBicycle01", "rustybicycle", "Hold the Drivables Boost key (set in the F10 menu) to stand up and sprint. It spends your own Action Points, so a courier who skipped cardio will notice."),
	("RustyBicycle02", "rustybicycle", "Hold Jump to pull a wheelie. At speed, hold the Drivables Boost key and press Jump to bunny hop over the obstacle instead of into it."),
	("RustyBicycle03", "rustybicycle", "Someone else pedalling past on a bike? Activate them to Steal it. They go flying, you ride off, it counts as assault, and they take it about as well as you'd expect."),
	("RustyBicycle04", "rustybicycle", "In a bicycle race, Attack kicks a rival and Strafe Left or Strafe Right picks the side. Ride through a glowing bundle for dynamite, then hold Aim to light it and let go to throw."),
	("RustyBicycle05", "rustybicycle", "A working bicycle leans beside the dead courier in Primm. He won't be needing it."),
	("Motorcycle01", "motorcycle", "Hold Jump for a wheelie. At speed, come off the throttle, tap Back, then quickly hold it for a stoppie. Records keeps your longest of each."),
	("Motorcycle02", "motorcycle", "Standing still, hold Forward and the Drivables Handbrake key (set in the F10 menu) for a burnout. Steer while the tyre's smoking and it becomes a donut."),
	("Motorcycle03", "motorcycle", "In the air, Forward and Back pitch the bike. Landing on both wheels is strongly recommended. Records counts the flips you manage in one jump."),
	("Motorcycle04", "motorcycle", "There's a broken motorbike outside the Prospector Saloon in Goodsprings. Repair 100 gets it going without parts, but the tank is bone dry."),
	("Motorcycle05", "motorcycle", "Thrown off? A marker floats over your ride until you walk back to it or climb on again. It takes one passenger on the back, too."),
	("Skateboard01", "skateboard", "Forward kicks, Back drags a foot to brake. Hold the Drivables Boost key (set in the F10 menu) for harder sprint kicks."),
	("Skateboard04", "skateboard", "Hold the Drivables Handbrake key to ride a manual. Hold it much past two seconds and the board will remind you who's in charge."),
	("Skateboard05", "skateboard", "Board got away from you? Light rides can be caught while still rolling: walk up and Activate to Take Control. Spare boards turn up by the Freeside gates."),
	("OldRustyCar01", "oldrustycar", "An abandoned car sits at El Dorado gas and service. Repair 75 gets it going without parts, but bring fuel: the tank is empty."),
	("OldRustyCar02", "oldrustycar", "Old Rusty seats three companions, and if Rex is one of them he settles on the floor in the back."),
	("OldRustyCar03", "oldrustycar", "Rolled it? Once the car has settled for a second, the Drivables Recover key (set in the F10 menu) rights it where it lies."),
	("OldRustyCar04", "oldrustycar", "If the handling feels too lively, or not lively enough, F10 > Settings > Driving has a Handling preset: Arcade, Balanced or Sim."),
	("Unicycle01", "unicycle", "The unicycle rides backwards for real. Hold Back and commit."),
	("Unicycle02", "unicycle", "Hold the Drivables Boost key (set in the F10 menu) to stand up and sprint, and press Jump to hop. No wheelies: there's only one wheel to work with."),
	("Unicycle03", "unicycle", "Never hop off near someone who wants you dead. A hostile close by will take your ride and come after you on it."),
	("Unicycle04", "unicycle", "A discarded unicycle lies beside the dumpster north-west of the Silver Rush in Freeside."),
	("Buggy73601", "buggy736", "The Type 736's windows shatter under gunfire and hard crashes. Stand behind it and Activate for Service: any Repair puts new glass in."),
	("Buggy73602", "buggy736", "Lean on the Drivables Horn key (set in the F10 menu) near people and some will react: a greeting, a glare, the odd insult. It never starts a fight."),
	("Buggy73603", "buggy736", "Every ride type keeps its own records: top speed, biggest jump, longest airtime and more. Find them under F10 > Controls > Records."),
	("Corvega01", "corvega", "The Corvega Atomic V8 runs on Reactor Coolant, not petrol. Its boot holds 500 lb, which is plenty for a courier who can't say no to loot."),
	("Corvega02", "corvega", "If a crash or a bullet pops the bonnet latch, it flaps about at speed. Keep your foot down for a few seconds and the wind takes it clean off."),
	("Corvega03", "corvega", "When a car drops to 15% condition it catches fire. You have about eight seconds to get out and get clear."),
	("Corvega04", "corvega", "Draw a pistol with the Drivables Weapon draw key (set in the F10 menu) and fire with Attack. The mouse wheel cycles through the pistols you carry."),
	("TruckFlatbed01", "truckflatbed", "The Flatbed hauls up to 3,000 lb. Stand behind it and Activate for Service to load up the storage."),
	("TruckFlatbed02", "truckflatbed", "Up to three companions ride along: one in the cab, the rest braced on the bed. Rex counts as one, and he doesn't hold on."),
	("TruckFlatbed03", "truckflatbed", "Tyres blow out from gunfire and heavy crashes, and a flat corner loses grip. Any Repair from Service behind the truck fixes it. There's no spare to carry."),
	("Wheelchair01", "wheelchair", "Hold Jump while rolling to rear the chair onto its back wheels. That little wheelie is how you tackle kerbs."),
	("Wheelchair02", "wheelchair", "Free wheelchairs wait outside the New Vegas Medical Clinic and in McCarran's medical tents. Nobody's signing them out."),
	("Wheelchair03", "wheelchair", "Slow riders make easy targets. A hostile who gets close can shove you straight out of the chair, so keep rolling."),
	("Wheelchair04", "wheelchair", "Missed a hint card? F10 > Controls > Tips lists every riding tip, and Reset Tips brings the cards back."),
	("Highwayman02", "highwayman", "See the black filler cap above the Highwayman's left rear wheel? So can everyone else. One good shot there sets the car alight."),
	("Highwayman03", "highwayman", "The Highwayman seats three companions. If Rex is one of them, he gets the back seat."),
	("Highwayman04", "highwayman", "The Highwayman runs on Energy Cells or Microfusion Cells and its boot holds 600 lb. Stand behind it and Activate for Service."),
	("PatrolCar01", "patrolcar", "In the Patrol Car, the Drivables Horn key (set in the F10 menu) switches the siren and the red and blue roof beacons on and off."),
	("PatrolCar02", "patrolcar", "Abandoned patrol cars sit outside the Searchlight police station and the Nevada Highway Patrol station. Repair 75 fixes them. Reactor Coolant not included."),
	("PatrolCar03", "patrolcar", "The Patrol Car has a proper back seat. Three companions fit, and Rex rides on the floor like a good K-9 unit."),
	("PatrolCar04", "patrolcar", "Headlights come on by themselves after sunset and indoors. The Drivables Headlights key (set in the F10 menu) overrides them until you get out."),
	("GolfCart03", "golfcart", "The golf cart runs on Energy Cells or Microfusion Cells and has a radio. The Drivables Radio power key switches it on, and Next radio station tunes whatever's in range."),
	("GolfCart04", "golfcart", "Each vehicle remembers its own radio station, so the cart can stay on one station while the truck plays another. It resets when you load a save."),
	("DeathCar01", "deathcar", "The Death Car seats three companions on its benches, and Rex takes the back seat if he's along."),
	("DeathCar02", "deathcar", "A burning car can set the ones parked beside it alight, one after another. Park accordingly."),
	("DeathCar03", "deathcar", "Shallow water is fine. Much past halfway up the body the engine floods, and all the way under the car is scrap."),
	("DeathCar04", "deathcar", "In the F10 Garage, V opens the showroom: turn the car, zoom in, and read its records and logbook. Enter fetches any ride you own."),
	("Hopper01", "hopper", "The Hopper bounces on its own. Forward puts more bounce into it and Strafe Left and Strafe Right steer."),
	("Hopper02", "hopper", "Hold Jump to squat, release to launch. The deeper the squat, the higher you go. Records keeps your highest bounce."),
	("Hopper03", "hopper", "It's a rubber ball, so walls and slopes bounce it right back. Gunfire is another matter: a hit can burst it with you on top."),
	("Hopper04", "hopper", "You can shoot from the Hopper, one-handed pistols only. The Drivables Weapon draw key (set in the F10 menu) gets one out and Attack fires it."),
	("Pogo01", "pogo", "The pogo stick bounces by itself. Hold Jump to squat and release it to launch higher."),
	("Pogo02", "pogo", "A discarded pogo stick lies beside the rubbish near Miguel's Pawn Shop in Westside."),
	("Pogo03", "pogo", "Pistols work on a pogo stick. Draw with the Drivables Weapon draw key (set in the F10 menu) and fire with Attack. Hitting anything is a separate question."),
	("HoverBike01", "hoverbike", "The Drivables Horn key (set in the F10 menu) fires the repulsor pulse and knocks nearby people flat. It counts as assault, so pick your crowd."),
	("HoverBike02", "hoverbike", "The repulsor spares your companions and anyone behind cover, and recharges in a couple of seconds. Records counts the most people floored by one pulse."),
	("HoverBike03", "hoverbike", "Jump makes the bike hop over low obstacles. It comes back down by itself and has to settle before the next hop."),
	("HoverBike04", "hoverbike", "Double-tap Strafe Left or Strafe Right to throw the bike sideways. Dodge distance and cooldown can be tuned in the F10 menu."),
	("HoverBike05", "hoverbike", "The hover bike runs on Energy Cells or Microfusion Cells and carries one passenger. The Drivables Handbrake key (set in the F10 menu) slows it down."),
	("Vertibird01", "vertibird", "Hold Jump to climb and Sneak to descend. The Drivables Landing gear key (set in the F10 menu) cycles the gear between automatic, down and up."),
	("Vertibird02", "vertibird", "Tap Ready Weapon for thermal view: white hot, then black hot, then off. Hold it instead to stow or arm the nose gun. Attack fires the gun."),
	("Vertibird03", "vertibird", "In thermal view, hold a target in the centre to lock it. Guided missiles from the Drivables Payload key (set in the F10 menu) will chase a lock outside the forward arc."),
	("Vertibird04", "vertibird", "The F10 menu refits the Vertibird: gatling or plasma nose gun, and guided missiles, rocket pods or a mini-nuke rack. The nukes come out of your own pockets."),
	("Vertibird05", "vertibird", "The Drivables Headlights key (set in the F10 menu) works the searchlight: aim it where you look, hold it on one spot, or switch it off."),
	("Vertibird06", "vertibird", "The crashed Vertibird can fly again. It takes Repair 100, one sensor module and some Reactor Coolant."),
	("Vertibird07", "vertibird", "Hover low over a crowd and the rotor wash can knock people off their feet. Guided missiles take the camera with them, unless you turn that down in F10."),
	("MotorChariot01", "motorchariot", "The Motor Chariot's driver stands on the cart behind the rail. There's room on the deck for one companion and a dog."),
	("MotorChariot02", "motorchariot", "Standing on an open cart means nothing between you and incoming fire. The Drivables Weapon draw key (set in the F10 menu) lets you answer back with a pistol."),
	("MotorChariot03", "motorchariot", "Being chased? Hold the Drivables Look back key (set in the F10 menu) to see who's gaining, then the Drivables Boost key to fix that."),
	("Formula01", "formula", "The Formula Racer has no lamps at all. Night driving is by moonlight and optimism."),
	("Formula02", "formula", "Single seat, so companions will have to walk. Storage holds about 50 lb: bring caps, leave the power armour."),
	("Formula03", "formula", "Prefer km/h? F10 > Settings > Display switches the speedometer between mph and km/h. The car stays exactly as fast."),
	("Boat0201", "boat02", "The launch beside Cottonwood Cove's northern jetty is free to take. The Legion's opinion was not sought."),
	("Boat0202", "boat02", "Activate at the helm parks the boat and leaves you standing on deck. Jumping overboard is your own business."),
	("Boat0203", "boat02", "Run aground? Vehicle recovery doesn't work on boats. Throw it in reverse and back off the bank."),
	("Boat0204", "boat02", "Two companions stand aboard and a dog rides on the engine cover. The radio works out on the lake too."),
	("SmallPlane01", "smallplane", "Hold Forward for throttle and Back to brake. The mouse pitches and banks, and Strafe Left and Strafe Right work the rudder."),
	("SmallPlane02", "smallplane", "The Drivables Cruise hold key (set in the F10 menu) keeps your altitude and heading until you take the controls back."),
	("SmallPlane03", "smallplane", "STALL WARNING on the dash means lower the nose and build speed, in that order."),
	("SmallPlane04", "smallplane", "The working plane at Searchlight airport comes with an empty tank. Bring a jerry can and Activate from behind for Service."),
	("SmallPlane05", "smallplane", "Cut the engine with the Drivables Ignition key (set in the F10 menu) and glide. Records keeps your longest engine-off glide. Landing is not included."),
	("B2901", "b29", "Finish Volare! and the Boomers' B-29 turns up at the end of the long runway at Nellis. It's yours, but bring Jerry Cans: the tanks are dry."),
	("B2902", "b29", "The Drivables Payload key (set in the F10 menu) drops a mini-nuke from the bomb bay, taken from your own inventory. A sight on screen shows where it will land."),
	("B2903", "b29", "Release a mini-nuke from at least 36 metres up. The blast reaches about 24, and you're meant to be outside it."),
	("B2904", "b29", "In trouble up there? Activate bails out, and Activate again opens the parachute. Records keeps your lowest pull, if you're around to read it."),
	("B2905", "b29", "Under the canopy, hold Back just before touchdown to flare and land softly."),
	("B2906", "b29", "Companions on board bail out when you do and open their own chutes. They may land before you. Try not to take it personally."),
	("Hovercraft01", "hovercraft", "A hovercraft is moored beside the dock at Fisherman's Pride Shack. Nobody has come back for it, and the fish aren't saying."),
	("Hovercraft02", "hovercraft", "Despite the skirt, the hovercraft only works on water. Run it up a beach and it stays there until you back it off."),
	("Hovercraft03", "hovercraft", "Activate at the handlebars to park and climb out onto the bow. The dock is a short hop away, the lake bed rather further."),
)


def record(form_id, name, texture, tip):
	return {
		"signature": "LSCR",
		"form_id": f"{form_id:08X}",
		"flags": "00000000",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"subrecords": [
			{"type": "EDID", "text": "DrvLoadScreen" + name + "\0"},
			{"type": "ICON", "text": TEXTURE_PREFIX + texture + ".dds\0"},
			{"type": "DESC", "text": tip + "\0"},
			{"type": "WMI1", "hex": LOADING_TIP_TYPE.to_bytes(4, "little").hex()},
		],
		"editor_id": "DrvLoadScreen" + name,
	}


def main():
	missing = sorted({texture for _, texture, _ in SCREENS if not (TEXTURES / (texture + ".dds")).is_file()})
	if missing:
		raise RuntimeError(f"no loading art for {', '.join(missing)}")
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	groups = [g for g in manifest["groups"] if g["signature"] == "LSCR"]
	if len(groups) > 1:
		raise RuntimeError("the manifest holds more than one LSCR group")
	if not groups:
		groups.append({"signature": "LSCR", "header_hex": GROUP_HEADER, "records": []})
		manifest["groups"].append(groups[0])
	screens = groups[0]["records"]
	screens[:] = [r for r in screens if not r.get("editor_id", "").startswith("DrvLoadScreen")]
	ours = {FIRST_FORM + i for i in range(len(SCREENS))}
	taken = {int(r["form_id"], 16) for r in manifest_records(manifest)}
	taken |= {form_id for _, form_id in manifest_blob_records(manifest)}
	if ours & taken:
		raise RuntimeError("a loading screen form id is already used")
	edids = {r.get("editor_id") for r in manifest_records(manifest)}
	if edids & {"DrvLoadScreen" + name for name, *_ in SCREENS}:
		raise RuntimeError("a loading screen editor id is already used")
	screens.extend(record(FIRST_FORM + i, *screen) for i, screen in enumerate(SCREENS))
	screens.sort(key=lambda r: int(r["form_id"], 16))
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	print(f"LSCR {FIRST_FORM:08X} to {FIRST_FORM + len(SCREENS) - 1:08X}, {len(SCREENS)} screens on "
		f"{len({t for _, t, _ in SCREENS})} textures, esp {len(data)} bytes {hashlib.sha256(data).hexdigest()[:12]}")


if __name__ == "__main__":
	main()
