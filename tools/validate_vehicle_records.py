import argparse
import struct
from pathlib import Path

from add_hopper_records import records as group_records, top_groups


def subrecords(record):
	size = struct.unpack_from("<I", record, 4)[0]
	body = record[24:24 + size]
	result = []
	offset = 0
	while offset < len(body):
		name = body[offset:offset + 4].decode("ascii")
		length = struct.unpack_from("<H", body, offset + 4)[0]
		result.append((name, body[offset + 6:offset + 6 + length]))
		offset += 6 + length
	assert offset == len(body)
	return result


def record(data, signature, form_id):
	needle = struct.pack("<I", form_id)
	position = 0
	while True:
		position = data.find(needle, position)
		assert position >= 0, f"{signature.decode()} {form_id:08X} missing"
		start = position - 12
		if start >= 0 and data[start:start + 4] == signature:
			size = struct.unpack_from("<I", data, start + 4)[0]
			return data[start:start + 24 + size]
		position += 1


def has_record(data, signature, form_id):
	try:
		record(data, signature, form_id)
		return True
	except AssertionError:
		return False


def one(subs, name):
	values = [value for key, value in subs if key == name]
	assert len(values) == 1, f"{name} count is {len(values)}"
	return values[0]


def validate_vehicle(data, form_id, body_id, hulk_id, editor_id, name, bounds,
		skeleton, body, hulk):
	bptd = subrecords(record(data, b"BPTD", body_id))
	assert one(bptd, "MODL") == skeleton + b"\0"
	assert sum(1 for key, value in bptd if key == "BPTN") == 1
	assert one(bptd, "BPNN") == b"Body\0"

	crea = subrecords(record(data, b"CREA", form_id))
	assert one(crea, "EDID") == editor_id + b"\0"
	assert one(crea, "FULL") == name + b"\0"
	assert one(crea, "OBND") == struct.pack("<6h", *bounds)
	assert one(crea, "MODL") == skeleton + b"\0"
	assert one(crea, "NIFZ") == body + b"\0"
	assert one(crea, "PNAM") == struct.pack("<I", body_id)
	assert not {"SPLO", "DEST", "DSTD", "DSTF", "SCRI", "PKID", "ZNAM", "LNAM", "CNAM"} & {
		key for key, value in crea}

	if hulk_id is None:
		return
	container = subrecords(record(data, b"CONT", hulk_id))
	assert one(container, "OBND") == struct.pack("<6h", *bounds)
	assert one(container, "MODL") == hulk + b"\0"


def validate_idle(data, form_id, editor_id, animation, loop_min=0, loop_max=0):
	idle = subrecords(record(data, b"IDLE", form_id))
	assert one(idle, "EDID") == editor_id + b"\0"
	assert one(idle, "MODL") == animation + b"\0"
	assert one(idle, "ANAM") == b"\0" * 8
	assert one(idle, "DATA") == struct.pack(
		"<BBBBHBB", 0x47, loop_min, loop_max, 0, 0, 1, 0)


def validate_death_effect(data, form_id, editor_id, model, force, damage, radius,
		light, sound_high, sound_low, flags=2, is_radius=0.0, impact_data=0,
		image_space=0):
	explosion = subrecords(record(data, b"EXPL", form_id))
	assert one(explosion, "EDID") == editor_id + b"\0"
	assert one(explosion, "MODL") == model + b"\0"
	values = struct.unpack("<fffIIIfIIfffB3x", one(explosion, "DATA"))
	assert values == (force, damage, radius, light, sound_high, flags,
		is_radius, impact_data, sound_low,
		0.0, 0.0, 0.0, 0)
	mnam = [value for key, value in explosion if key == "MNAM"]
	assert mnam == ([struct.pack("<I", image_space)] if image_space else [])


def validate_door_prop(data, form_id, editor_id, model):
	prop = subrecords(record(data, b"MSTT", form_id))
	assert one(prop, "EDID") == editor_id + b"\0"
	assert one(prop, "MODL") == model + b"\0"
	assert one(prop, "DATA") == b"\0"
	assert not {"FULL", "SCRI", "DEST"} & {key for key, value in prop}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	data = Path(args.esp).read_bytes()
	tes4_size = struct.unpack_from("<I", data, 4)[0]
	tes4 = subrecords(data[:24 + tes4_size])
	version, records, next_id = struct.unpack("<fII", one(tes4, "HEDR"))
	assert abs(version - 1.34) < 0.001
	form_ids = [form_id for group_offset, group_size, _ in top_groups(data)
		for _, _, _, form_id in group_records(data, group_offset, group_size)]
	assert records == len(form_ids)
	assert next_id > max(form_id & 0xFFFFFF for form_id in form_ids if form_id >> 24 == 1)
	assert [value for name, value in tes4 if name == "MAST"] == [b"FalloutNV.esm\0"]
	assert not has_record(data, b"KEYM", 0x01000AE1)
	assert b"DrvVehicleKey\0" not in data
	assert not has_record(data, b"PROJ", 0x01000AE3)
	assert not has_record(data, b"WEAP", 0x01000AE4)
	assert b"DrvHMGTracer\0" not in data
	assert b"DrvHMG\0" not in data
	assert b"thefrontier" not in data.lower()
	jerry_can = subrecords(record(data, b"MISC", 0x01000AE2))
	assert one(jerry_can, "EDID") == b"DrvJerrycan\0"
	assert one(jerry_can, "OBND") == struct.pack("<6h", -13, -6, 0, 13, 6, 34)
	assert one(jerry_can, "MODL") == b"drivables\\clutter\\jerry_can.nif\0"
	assert one(jerry_can, "ICON") == b"drivables\\interface\\icons\\jerry_can.dds\0"
	assert not has_record(data, b"BPTD", 0x01000AEB)
	assert not has_record(data, b"CREA", 0x01000AEC)
	assert not has_record(data, b"CONT", 0x01000AED)
	onebody_specs = (
		(0x01000ADB, b"DrvBuggy\0", b"Buggy\0",
			b"drivables\\buggy\\buggy_onebody.nif\0"),
		(0x01000ADF, b"DrvHotrod\0", b"Hotrod\0",
			b"drivables\\hotrod\\hotrod_onebody.nif\0"),
		(0x01000AE6, b"DrvRustyBicycle\0", b"Rusty Bicycle\0",
			b"drivables\\bicycle\\bicycle_onebody.nif\0"),
		(0x01000AE9, b"DrvMotorcycle\0", b"Motorcycle\0",
			b"drivables\\motorcycle\\motorcycle_onebody.nif\0"),
		(0x01000AEF, b"DrvSkateboard\0", b"Skateboard\0",
			b"drivables\\skateboard\\skateboard_onebody.nif\0"),
		(0x01000AF3, b"DrvOldRustyCar\0", b"Old Rusty Car\0",
			b"drivables\\old_rusty_car\\old_rusty_car_onebody.nif\0"),
		(0x01000AF6, b"DrvUnicycle\0", b"Unicycle\0",
			b"drivables\\unicycle\\unicycle_onebody.nif\0"),
		(0x01000AF8, b"DrvBuggy736\0", b"Type 736 Buggy\0",
			b"drivables\\buggy_736\\buggy_736_onebody.nif\0"),
		(0x01000AFB, b"DrvCorvega\0", b"Corvega Atomic V8\0",
			b"drivables\\corvega\\corvega_onebody.nif\0"),
		(0x01000AFE, b"DrvTruckFlatbed\0", b"Flatbed Truck\0",
			b"drivables\\truck_flatbed\\truck_flatbed_onebody.nif\0"),
		(0x01000B01, b"DrvWheelchair\0", b"Wheelchair\0",
			b"drivables\\wheelchair\\wheelchair_onebody.nif\0"),
		(0x01000B03, b"DrvHighwayman\0", b"Highwayman\0",
			b"drivables\\highwayman\\highwayman_onebody.nif\0"),
		(0x01000B10, b"DrvPatrolCar\0", b"Patrol Car\0",
			b"drivables\\patrol_car\\patrol_car_onebody.nif\0"),
		(0x01000B14, b"DrvGolfCart\0", b"Golf Cart\0",
			b"drivables\\golf_cart\\golf_cart_onebody.nif\0"),
		(0x01000B17, b"DrvDeathCar\0", b"Death Car\0",
			b"drivables\\death_car\\death_car_onebody.nif\0"),
		(0x01000B26, b"DrvHopper\0", b"Hopper\0",
			b"drivables\\hopper\\hopper_onebody.nif\0"),
		(0x01000B2A, b"DrvPogo\0", b"Pogo Stick\0",
			b"drivables\\pogo\\pogo_onebody.nif\0"),
		(0x01000B2D, b"DrvHoverBike\0", b"Hover Bike\0",
			b"drivables\\hoverbike\\hoverbike_onebody.nif\0"),
		(0x01000BAD, b"DrvMotorChariot\0", b"Motor Chariot\0",
			b"drivables\\motor_chariot\\motor_chariot_onebody.nif\0"),
		(0x01000BBB, b"DrvFormula\0", b"Formula Racer\0",
			b"drivables\\formula\\formula_onebody.nif\0"),
		(0x01000BBD, b"DrvFormulaRed\0", b"Formula Racer\0",
			b"drivables\\formula\\formula_onebody.nif\0"),
		(0x01000BBE, b"DrvFormulaGreen\0", b"Formula Racer\0",
			b"drivables\\formula\\formula_onebody.nif\0"),
		(0x01000BBF, b"DrvFormulaRust\0", b"Formula Racer\0",
			b"drivables\\formula\\formula_onebody.nif\0"),
	)
	for public_id, public_edid, name, model in onebody_specs:
		assert not has_record(data, b"CREA", public_id)
		public = subrecords(record(data, b"CONT", public_id))
		assert one(public, "EDID") == public_edid
		assert one(public, "FULL") == name
		assert one(public, "MODL") == model
		#DrvVehicleActivationScript, the one script a driven hull carries
		assert one(public, "SCRI") == struct.pack("<I", 0x01000E40)
		assert "DEST" not in {key for key, value in public}
	obsolete_proxies = {
		0x01000B05, 0x01000B06, 0x01000B07, 0x01000B08, 0x01000B09,
		0x01000B0A, 0x01000B0B, 0x01000B0C, 0x01000B0D, 0x01000B0F,
		0x01000B12, 0x01000B16, 0x01000B1A, 0x01000B1C, 0x01000B1E,
		0x01000B1F, 0x01000B2E, 0x01000B2F, 0x01000B30, 0x01000B31,
		0x01000B32, 0x01000B33, 0x01000B34, 0x01000B35, 0x01000B36,
		0x01000B37,
	}
	for proxy_id in obsolete_proxies:
		assert not has_record(data, b"CONT", proxy_id)
	validate_idle(data, 0x01000B1D, b"DrvWheelchairBodyIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvWheelchairRider.kf")
	validate_idle(data, 0x01000B27, b"DrvMotorcycleRiderIdle",
		b"Characters\\_1stPerson\\IdleAnims\\Drivables\\SpecialIdle_DrvMotorcycleArms.kf")
	validate_idle(data, 0x01000B28, b"DrvMotorcycleBodyIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvMotorcycleRider.kf")
	validate_idle(data, 0x01000C3E, b"DrvHoverBikeBodyIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvHoverBikeRider.kf")
	validate_idle(data, 0x01000B2B, b"DrvPogoBodyIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvPogoRider.kf")
	validate_idle(data, 0x01000BAE, b"DrvChariotBodyIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvChariotRider.kf")
	validate_idle(data, 0x01000C12, b"DrvDogPassengerIdle",
		b"Creatures\\Dog\\IdleAnims\\Drivables\\SpecialIdle_DrvDogPassenger.kf")
	validate_idle(data, 0x01000C13, b"DrvChariotPassengerIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvChariotPassenger.kf")
	validate_idle(data, 0x01000BB7, b"DrvChariotBodyIdleLeft",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvChariotRiderLeft.kf")
	validate_idle(data, 0x01000BB8, b"DrvChariotBodyIdleRight",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvChariotRiderRight.kf")
	chariot_hulk = subrecords(record(data, b"CONT", 0x01000BB6))
	assert one(chariot_hulk, "EDID") == b"DrvMotorChariotHulk\0"
	assert one(chariot_hulk, "MODL") == b"drivables\\motor_chariot\\motor_chariot_hulk.nif\0"
	formula_hulk = subrecords(record(data, b"CONT", 0x01000BBC))
	assert one(formula_hulk, "EDID") == b"DrvFormulaHulk\0"
	assert one(formula_hulk, "MODL") == b"drivables\\formula\\formula_hulk.nif\0"
	#a livery swaps the body shapes to its own texture set, the rusty one the wheels and interior too
	for livery_id, set_ids, expected in ((0x01000BBD, (0x01000BC0,), 7), (0x01000BBE, (0x01000BC1,), 7),
			(0x01000BBF, (0x01000BC2, 0x01000BC3, 0x01000BC4), 12)):
		swaps = one(subrecords(record(data, b"CONT", livery_id)), "MODS")
		count = struct.unpack_from("<I", swaps)[0]
		assert count == expected, (hex(livery_id), count)
		referenced = set()
		at = 4
		for _ in range(count):
			length = struct.unpack_from("<I", swaps, at)[0]
			referenced.add(struct.unpack_from("<I", swaps, at + 4 + length)[0])
			at += 4 + length + 8
		assert referenced == set(set_ids), (hex(livery_id), referenced)
		for set_id in set_ids:
			texture_set = subrecords(record(data, b"TXST", set_id))
			assert one(texture_set, "TX00").startswith(b"drivables\\formula_")
			assert one(texture_set, "TX01").endswith(b"_n.dds\0")
	validate_idle(data, 0x01000B38, b"DrvPillionBodyIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvPillion.kf")
	validate_idle(data, 0x01000C3F, b"DrvHoverBikePillionIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvHoverBikePillion.kf")
	validate_idle(data, 0x01000B48, b"DrvGolfCartDriverIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvGolfCartDriver.kf",
		0xFF, 0xFF)
	validate_idle(data, 0x0147B49E, b"DrvBoatDriverFittedIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvBoatDriverFitted.kf",
		0xFF, 0xFF)
	validate_idle(data, 0x0147B4A3, b"DrvBoatDriverLeftIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvBoatDriverLeft.kf",
		0xFF, 0xFF)
	validate_idle(data, 0x0147B4A4, b"DrvBoatDriverRightIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvBoatDriverRight.kf",
		0xFF, 0xFF)
	validate_idle(data, 0x0147B49F, b"DrvHovercraftDriverFittedIdle",
		b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvHovercraftDriverFitted.kf",
		0xFF, 0xFF)
	stunt_ramp = subrecords(record(data, b"STAT", 0x01000B1B))
	assert one(stunt_ramp, "EDID") == b"DrvStuntRamp\0"
	assert one(stunt_ramp, "FULL") == b"Wooden Stunt Ramp\0"
	assert one(stunt_ramp, "OBND") == struct.pack("<6h", -347, -1432, 0, 347, 0, 306)
	assert one(stunt_ramp, "MODL") == b"drivables\\stunt_ramp.nif\0"
	validate_death_effect(data, 0x01000B39, b"DrvVehicleDeathBlast",
		b"drivables\\effects\\vehicle_death_blast.nif", 50.0, 100.0, 768.0,
		0x00014BFF, 0x0001BD5F, 0x0001BD60, 0x0B, 1800.0,
		0x000A9D71, 0x00019CED)
	validate_death_effect(data, 0x01000B3A, b"DrvVehicleWreckFire",
		b"drivables\\effects\\vehicle_wreck_fire.nif", 0.0, 0.0, 256.0,
		0, 0, 0)
	door_props = (
		(0x01000B3B, b"DrvHotrodDoorLeft", b"drivables\\hotrod\\hotrod_door_left.nif"),
		(0x01000B3C, b"DrvHotrodDoorRight", b"drivables\\hotrod\\hotrod_door_right.nif"),
		(0x01000B3D, b"DrvOldRustyDoorLeft", b"drivables\\old_rusty_car\\old_rusty_car_door_left.nif"),
		(0x01000B3E, b"DrvOldRustyDoorRight", b"drivables\\old_rusty_car\\old_rusty_car_door_right.nif"),
		(0x01000B3F, b"DrvCorvegaDoorLeft", b"drivables\\corvega\\corvega_door_left.nif"),
		(0x01000B40, b"DrvCorvegaDoorRight", b"drivables\\corvega\\corvega_door_right.nif"),
		(0x01000B41, b"DrvFlatbedDoorLeft", b"drivables\\truck_flatbed\\truck_flatbed_door_left.nif"),
		(0x01000B42, b"DrvFlatbedDoorRight", b"drivables\\truck_flatbed\\truck_flatbed_door_right.nif"),
		(0x01000B43, b"DrvHighwaymanDoorLeft", b"drivables\\highwayman\\highwayman_door_left.nif"),
		(0x01000B44, b"DrvHighwaymanDoorRight", b"drivables\\highwayman\\highwayman_door_right.nif"),
		(0x01000B45, b"DrvDeathCarDoorLeft", b"drivables\\death_car\\death_car_door_left.nif"),
		(0x01000B46, b"DrvDeathCarDoorRight", b"drivables\\death_car\\death_car_door_right.nif"),
	)
	for form_id, editor_id, model in door_props:
		validate_door_prop(data, form_id, editor_id, model)
	motorcycle_hulk = subrecords(record(data, b"CONT", 0x01000AEA))
	assert one(motorcycle_hulk, "MODL") == b"drivables\\motorcycle\\motorcycle_hulk.nif\0"
	print("vehicle records passed")


if __name__ == "__main__":
	main()
