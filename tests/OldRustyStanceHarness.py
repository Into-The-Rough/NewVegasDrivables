"""Keep Old Rusty at its original authored stance with matching runtime attachments."""

import configparser
import hashlib
import io
import re
import subprocess
import sys
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_vehicle_onebody import load, body_summary
from fit_old_rusty_lower_hull import DIRECTORY
from build_vehicle_door_props import door_parts
from car_crush_collision import bake
from build_car_crush_assets import bake as bake_crush, BSA
from bsa_archive import BSAReader

BASELINE = "08b7c4003cf7628a6ea174c5a485c930bb7e5025"


def baseline(path, revision=BASELINE):
	model = N.Data()
	model.read(io.BytesIO(subprocess.check_output([
		"git", "show", revision + ":" + path.relative_to(ROOT).as_posix()], cwd=ROOT)))
	return model


def rendered(root):
	result = {}
	for shape in root.tree():
		if not isinstance(shape, N.NiTriBasedGeom):
			continue
		vertices = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
		matrix = np.array(shape.get_transform(root).as_list())
		result[shape.name] = np.array([v.as_list() for v in vertices]) @ matrix[:3, :3] + matrix[3, :3]
	return result


for suffix in ("onebody", "physproxy"):
	path = DIRECTORY / f"old_rusty_car_{suffix}.nif"
	old, new = baseline(path), load(path)
	a, b = old.roots[0], new.roots[0]
	assert not any(e.name == b"DrvChassisClearance" for e in b.get_extra_datas())
	before, after = rendered(baseline(path, "373fcc55c").roots[0]), rendered(b)
	assert before.keys() == after.keys()
	for name, vertices in before.items():
		assert np.allclose(after[name], vertices, atol=0.0001), name
	props_a, props_b = body_summary(a.collision_object.body), body_summary(b.collision_object.body)
	props_a.pop("hull")
	props_b.pop("hull")
	assert props_a == props_b, "body transform, COM, mass or inertia departed from the original stance"
	old_shape = a.collision_object.body.shape.sub_shapes[0]
	for shape in b.collision_object.body.shape.sub_shapes:
		assert shape.radius == old_shape.radius and shape.material.material == old_shape.material.material
		vertices = np.array([v.as_list()[:3] for v in shape.vertices])
		planes = np.array([n.as_list() for n in shape.normals])
		assert np.max(vertices @ planes[:, :3].T + planes[:, 3]) < 0.0001
		assert len(vertices) <= 64
	if suffix == "onebody":
		for name in ("BumperFront", "BumperRear"):
			line = next(line for line in (ROOT / "drivables/BumperProfiles.h").read_text().splitlines()
				if '"OldRusty' in line and f'"{name}"' in line)
			arrays = re.findall(r"\{([^{}]+)\}", line)
			pivot, offset, low, high = [np.array([float(n.strip().removesuffix('f')) for n in a.split(',')]) for a in arrays[:4]]
			hinge, parts, points = door_parts(new, name)
			points = np.array(points)
			assert np.allclose(pivot, hinge, atol=.001), name
			assert np.allclose(low, points.min(axis=0), atol=.001), name
			assert np.allclose(high, points.max(axis=0), atol=.001), name
			assert np.allclose(offset, (low + high) / 2 - pivot, atol=.001), name
		print("PASS runtime bumper pivots, contact bounds and debris offsets match the original stance")
		line = next(line for line in (ROOT / "drivables/GeneratedDoorProfiles.h").read_text().splitlines() if '0x000AF3' in line)
		arrays = re.findall(r"\{([^{}]+)\}", line)
		for side, name in enumerate(("DoorFL", "DoorFR")):
			low, high = [np.array([float(n.strip().removesuffix('f')) for n in a.split(',')]) for a in arrays[side*3:side*3+2]]
			_, _, points = door_parts(new, name)
			points = np.array(points)
			assert np.all(points.min(axis=0) >= low - .001), name
			assert np.all(points.max(axis=0) <= high + .001), name
		print("PASS doors remain inside runtime damage regions")
	print(f"PASS {suffix}: original body/wheel/attachment positions and COM, no lift marker")

model = DIRECTORY / "old_rusty_car_onebody.nif"
digest = hashlib.sha256(model.read_bytes()).digest()
folder = ROOT / "mod/meshes/drivables/effects/carcrush"
collision = folder / "drv_old_rusty_car_onebody.ccollision"
assert collision.read_bytes() == bake(load(model), "meshes\\drivables\\old_rusty_car\\old_rusty_car_onebody.nif", digest)
crush = folder / "drv_old_rusty_car_onebody.ccrush"
assert crush.read_bytes()[140:172] == digest
assert crush.read_bytes() == bake_crush(BSAReader(str(BSA)), "meshes\\drivables\\old_rusty_car\\old_rusty_car_onebody.nif", [ROOT / "mod"], True)[0]
loader = load(folder / "drv_old_rusty_car_onebody.load.nif")
assert loader.roots[0].name == ("DrvLoad_" + digest.hex()).encode()
assert not (ROOT / "tools/raise_old_rusty_chassis.py").exists()
assert "raise_old_rusty_chassis" not in (ROOT / "tools/build_vehicle_onebody.py").read_text()
print("PASS matching damage assets and no automatic chassis-lift build step")

config = configparser.ConfigParser(interpolation=None)
config.read(ROOT / "config/NewVegasDrivables.ini")
profile = config["Vehicle7"]
for key, expected in (("fHitchZ", 35), ("fDriverSeatZ", 20), ("fSeat1stZ", 100), ("fDynamicsCGHeight", 43)):
	assert profile.getfloat(key) == expected, key
assert profile.getint("bCompliantSuspension") == 1
for axle in ("F", "R"):
	assert profile.getfloat("springCompression" + axle) == profile.getfloat("WheelTravelUp" + axle)
print("PASS original seat/camera/hitch/CG heights, coupled suspension and measured travel retained")
