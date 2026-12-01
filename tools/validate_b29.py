"""Check the B-29 rig, records and profile against the flight model's authored numbers."""
import configparser, hashlib, json, math, struct, subprocess, tempfile, time, wave
from pathlib import Path
if not hasattr(time, 'clock'): time.clock = time.perf_counter
import numpy as np
from pyffi.formats.nif import NifFormat as N
from bsa_archive import BSAReader
from encode_ogg_sounds import shipped_master
from build_vertibird_onebody import load, find
from make_esp import manifest_records, value_bytes, build_esp
from validate_profiles import PROFILE_KEYS

ROOT = Path(__file__).resolve().parents[1]
GAME = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')


def spec(which='b29'):
	"""Compile and run the runtime's own spec so the checks cannot drift from the header."""
	out = Path(tempfile.mkdtemp()) / 'dump'
	subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(ROOT),
		str(ROOT / 'tools/dump_plane_spec.cpp'), '-o', str(out)], check=True)
	return json.loads(subprocess.run([str(out), which], check=True, capture_output=True, text=True).stdout)


def retract(wheel):
	"""Where the wheel ends up with the gear up, the way MatrixFromEuler at 0xA59540 builds it."""
	pivot = np.array(wheel['pivot'], dtype=float)
	local = np.array([wheel['x'], wheel['y'], wheel['z']]) - pivot
	a, b = -math.pi / 2 * wheel['fold'][0], -math.pi / 2 * wheel['fold'][1]
	cx, sx, cy, sy = math.cos(a), math.sin(a), math.cos(b), math.sin(b)
	m = np.array([[cy, 0, -sy], [sx * sy, cx, sx * cy], [cx * sy, -sx, cx * cy]])
	return pivot + m @ local


def geometry(node, offset=None):
	"""Every shape under a node, with the translation accumulated down to it."""
	here = np.zeros(3) if offset is None else offset
	here = here + np.array(node.translation.as_list())
	if getattr(node, 'data', None) is not None and getattr(node.data, 'vertices', None):
		yield node, here
	for child in getattr(node, 'children', None) or []:
		if child is not None: yield from geometry(child, here)


def main():
	s = spec()
	assert s['profile'] == 0x000C39
	report = json.loads((ROOT / 'mod/meshes/drivables/b29/build_report.json').read_text())

	ini = configparser.ConfigParser(interpolation=None); ini.optionxform = str
	ini.read(ROOT / 'config/NewVegasDrivables.ini')
	c = ini['Vehicle37']
	assert PROFILE_KEYS <= set(c)
	assert c['sForm'] == 'New Vegas Drivables.esm|000C39' and c['sHulkID'] == '000C3A'
	assert all(c.getint(k) == 1 for k in ['bFixedWing', 'bOneBody', 'bHavokDrive', 'bFuel', 'bHasRadio'])
	assert all(c.getint(k, fallback=0) == 0 for k in ['bBoat', 'bNodeWheels', 'bBoost', 'bTyrePop',
		'bAnimatedDoors', 'bDriveByWeapons', 'bHoverBike', 'bHopper', 'bCreatureAnims'])
	assert c.getfloat('fMass') == s['mass'], (c.getfloat('fMass'), s['mass'])
	assert c.getfloat('fTopSpeed') / 70 > s['approach']
	assert c['sAudioProfile'] == 'b29'
	assert c.getfloat('fDriverSeatFwd') == 660 and c.getfloat('fDriverSeatZ') == 167.28
	assert c['sDriverIdleID'] == '24BA6E'
	#the exit must clear the outboard propeller disc but stay under the wing
	tip = max(abs(y) for y in s['engineY']) + 208
	assert tip < c.getfloat('fExitSideOffset') < 1789
	assert s['engines'] == 4 and len(s['nodes']) == 4

	audio = configparser.ConfigParser(interpolation=None); audio.optionxform = str
	audio.read(ROOT / 'config/NewVegasDrivablesAudio.ini')
	profile = audio['AudioProfile.b29']
	assert profile['sVehicleProfile'] == 'Vehicle37'
	sound = 'sound/fx/drivables/b29/'
	built = json.loads((ROOT / 'mod' / sound / 'build_report.json').read_text())
	for output in built['outputs']:
		#a sample that ships as its ogg twin keeps its wav in the sound backup
		path = shipped_master(sound + output['file'])
		assert hashlib.sha256(path.read_bytes()).hexdigest() == output['sha256'], output['file']
		with wave.open(str(path), 'rb') as w:
			assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, 22050)
			samples = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').astype(float) / 32767
		assert len(samples) > 0 and np.max(np.abs(samples)) < .95
		if '_lp' in path.name: assert abs(samples[0] - samples[-1]) < .015, output['file']
	#the engine plays a bank at rpm over the bank's rpm, so its pitch must track that rpm
	banks = {b['file']: b for b in built['banks']}
	low, high = profile.getfloat('fPitchMinimum'), profile.getfloat('fPitchMaximum')
	for layer in ('off', 'on'):
		entries = [profile[f'engine.{layer}.{i}'].split('|')
			for i in range(profile.getint(f'engine.{layer}.count'))]
		assert len(entries) == len(banks)
		for rpm, sample, _ in entries:
			name = sample.rsplit('\\', 1)[1]
			assert shipped_master(sample.split('Data\\', 1)[1].replace('\\', '/')), sample
			assert float(rpm) == banks[name]['rpm'], (name, rpm)
		#a bank silenced by the pitch gate inside its own crossfade would leave a hole
		edges = sorted(float(e[0]) for e in entries)
		for lower, upper in zip(edges, edges[1:]):
			assert low <= lower / upper and upper / lower <= high, (lower, upper)
	for key, seconds in (('sSample.start', 'fStartSeconds'), ('sSample.shutdown', 'fShutdownSeconds')):
		name = profile[key].rsplit('\\', 1)[1]
		played = next(o for o in built['outputs'] if o['file'] == name)
		assert profile.getfloat(seconds) <= played['seconds'] + .01, (name, played['seconds'])
	#rpm 800 at idle and 2700 at full power, from Plane.cpp
	for rpm in (800, 2700):
		assert any(low <= rpm / b['rpm'] <= high for b in built['banks']), rpm

	#the gear proxy carries the collision the retractable hull cannot
	assert c['sGearCollisionID'] == '000C3C'
	gear = json.loads((ROOT / 'mod/meshes/drivables/b29/gear_collision_report.json').read_text())
	proxy = ROOT / 'mod/meshes/drivables/b29/b29_gear_collision.nif'
	assert hashlib.sha256(proxy.read_bytes()).hexdigest() == gear['sha256']
	shell = N.Data()
	with proxy.open('rb') as stream: shell.read(stream)
	bodies = [b for r in shell.roots for b in r.tree() if type(b).__name__.startswith('bhkRigidBody')]
	assert len(bodies) == 1
	proxyBody = bodies[0]
	#static layer and zero mass, so it never enters the flight model's own physics
	assert proxyBody.havok_col_filter.layer == 1 and proxyBody.mass == 0
	assert proxyBody.motion_system == 4 and not (proxyBody.havok_col_filter.flags_and_part_number & 0x40)
	assert not [b for r in shell.roots for b in r.tree()
		if type(b).__name__ in ('NiTriShape', 'NiTriStrips')]
	faces = [np.array([[n.x, n.y, n.z, n.w * 7] for n in child.normals])
		for child in proxyBody.shape.sub_shapes]
	assert len(faces) == gear['sub_shapes'] == proxyBody.shape.num_sub_shapes
	def solid(point, slack=4.0):
		return any(np.all(f[:, :3] @ point + f[:, 3] <= slack) for f in faces)
	#every wheel centre, and then the gear itself, because walking through it is the fault
	for index, wheel in enumerate(s['wheels']):
		assert solid(np.array([wheel['x'], wheel['y'], wheel['z']])), index
	from build_gear_collision import gear_geometry, AIRCRAFT
	gearParts = gear_geometry('b29')
	assert sorted(gearParts) == sorted(AIRCRAFT['b29']['parts'])
	for name in gearParts:
		points = gearParts[name]
		covered = sum(1 for point in points if solid(point))
		assert covered >= len(points) * .9, (name, covered, len(points))

	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
	records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	assert (ROOT / 'dist/New Vegas Drivables.esm').read_bytes() == build_esp(manifest)
	#the vanilla hangar and lake B-29 scenery must stay untouched
	for vanilla in (0x001067F5, 0x001067F4, 0x00108DA0):
		assert vanilla not in records

	archives = [BSAReader(GAME / f) for f in ['Fallout - Textures.bsa', 'Fallout - Textures2.bsa']]
	live = None
	static_record = records[0x01000C3C]
	assert static_record['signature'] == 'MSTT' and static_record['editor_id'] == 'DrvB29GearCollision'
	static_sub = {x['type']: value_bytes(x) for x in static_record['subrecords']}
	assert static_sub['MODL'].decode().rstrip('\0') == 'drivables\\b29\\b29_gear_collision.nif'
	assert list(struct.unpack('<6h', static_sub['OBND'])) == gear['bounds']
	for fid, model, expected in ((0x01000C39, 'b29_onebody.nif', report['bounds']),
			(0x01000C3A, 'b29_wreck.nif', report['wreck_bounds'])):
		record = records[fid]; assert record['signature'] == 'CONT'
		sub = {x['type']: value_bytes(x) for x in record['subrecords']}
		assert sub['MODL'].decode().rstrip('\0') == 'drivables\\b29\\' + model
		bounds = np.array(struct.unpack('<6h', sub['OBND'])).reshape(2, 3)
		assert list(bounds.reshape(6)) == list(expected), (model, bounds.reshape(6), expected)
		data = load(ROOT / 'mod/meshes' / sub['MODL'].decode().rstrip('\0').replace('\\', '/'))
		root = data.roots[0]; nodes = list(root.tree())
		body = root.collision_object.body
		assert len([n for n in nodes if isinstance(n, N.bhkRigidBody)]) == 1
		assert body.mass == s['mass']
		assert int(body.motion_system) == 3 and int(body.quality_type) == 5
		assert int(body.havok_col_filter.layer) == int(body.havok_col_filter_copy.layer) == 35
		for i, value in enumerate(s['inertia'], 1):
			assert abs(getattr(body.inertia, f'm_{i}{i}') - value * 100) < value, i
		assert abs(body.center.x * 7 - s['centreX']) < 1 and abs(body.center.z * 7 - s['centreZ']) < 1
		for part in body.shape.sub_shapes:
			assert isinstance(part, N.bhkConvexVerticesShape) and part.num_vertices <= 64
			v = np.array([x.as_list()[:3] for x in part.vertices])
			p = np.array([x.as_list() for x in part.normals])
			assert np.isfinite(v).all() and np.all(p[:, :3] @ v.T + p[:, 3, None] < .001)
		triangles = 0
		for n in nodes:
			if isinstance(n, N.NiAVObject):
				assert np.linalg.det(n.rotation.as_list()) > .99, n.name
			if isinstance(n, N.NiTriBasedGeom):
				transform = n.get_transform(root)
				points = np.array([(v * transform).as_list() for v in n.data.vertices])
				assert np.isfinite(points).all()
				assert (points >= bounds[0] - .5).all() and (points <= bounds[1] + .5).all(), (n.name, points.min(0), points.max(0))
				normals = np.array([v.as_list() for v in n.data.normals])
				assert np.allclose(np.linalg.norm(normals, axis=1), 1, atol=.02), n.name
				triangles += len(n.data.get_triangles())
			paths = list(n.textures) if isinstance(n, N.BSShaderTextureSet) else []
			if isinstance(n, N.BSShaderNoLightingProperty): paths = [n.file_name]
			for raw in paths:
				path = raw.decode().replace('\\', '/').lower()
				if path:
					assert (ROOT / 'mod' / path).is_file() or any(a.extract(path) is not None for a in archives), path
		print(sub['FULL'].decode().rstrip('\0'), triangles, 'triangles; collision, transforms, bounds and textures passed')
		if fid == 0x01000C39: live = root

	#every node the flight module writes each frame has to exist under its exact name
	required = ['Bip01', 'Base', 'RotControl', 'Body', 'PlaneAileronL', 'PlaneAileronR',
		'PlaneFlapL', 'PlaneFlapR', 'PlaneElevator', 'PlaneRudder',
		'PlaneSeat', 'PlaneCamera', 'PlaneExit',
		'PlaneDialSpeed', 'PlaneDialHeight', 'PlaneDialHeading', 'PlaneDialClimb',
		'PlaneCockpitDay', 'PlaneCockpitNight',
		'PlaneTrailL', 'PlaneTrailR', 'PlaneVapourL', 'PlaneVapourR',
		'PlaneWashL', 'PlaneWashR', 'PlaneWashSourceL', 'PlaneWashSourceR',
		'PlaneDustL', 'PlaneDustR', 'PlaneSprayL', 'PlaneSprayR',
		'PlaneGritL', 'PlaneGritR', 'PlaneSparksL', 'PlaneSparksR',
		'PlaneMesh_body', 'PlaneMesh_wingL', 'PlaneMesh_wingR']
	for i in range(4):
		required += [f'PlanePropMount{i}', f'PlaneProp{i}', f'PlaneBlade{i}', f'PlaneBlur{i}', f'PlaneSmoke{i}']
	for i in range(3):
		required += [f'PlaneGear{i}', f'PlaneSteer{i}', f'PlaneWheel{i}']
	for name in required:
		assert find(live, name) is not None, name

	#a control surface hinges on its leading edge, so none of it may sit ahead of the pivot
	for name in ('PlaneAileronL', 'PlaneAileronR', 'PlaneFlapL', 'PlaneFlapR',
			'PlaneElevator', 'PlaneRudder'):
		nose = max(v.x for shape, _ in geometry(find(live, name)) for v in shape.data.vertices)
		assert nose < 1, (name, nose)
	#and the rudder is about a third of the vertical tail, not an all-moving fin
	moving, fixed = 0.0, 0.0
	for shape, offset in geometry(live):
		verts = np.array([[v.x, v.y, v.z] for v in shape.data.vertices]) + offset
		faces = np.array([verts[list(t)] for t in shape.data.get_triangles()])
		if not len(faces): continue
		area = .5 * np.linalg.norm(np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0]), 1, -1)
		tail = (np.abs(faces.mean(1)[:, 1]) < 40) & (faces.mean(1)[:, 2] > 380)
		if 'Rudder' in str(shape.name): moving += area[tail].sum()
		else: fixed += area[tail].sum()
	share = moving / (moving + fixed)
	assert .28 < share < .38, share

	#the wheels the physics probes must sit where the spec says, with the oleo fully extended
	for i, wheel in enumerate(s['wheels']):
		gear = find(live, f'PlaneGear{i}'); steer = find(live, f'PlaneSteer{i}')
		pivot = np.array(gear.translation.as_list())
		assert np.allclose(pivot, wheel['pivot'], atol=1), (i, pivot, wheel['pivot'])
		place = pivot + np.array(steer.translation.as_list())
		assert np.allclose(place, [wheel['x'], wheel['y'], wheel['z']], atol=1), (i, place, wheel)
		assert abs(steer.translation.z - wheel['rest']) < .1, (i, steer.translation.z, wheel['rest'])
		#the retracted leg must tuck inside the airframe, never through the skin
		x, y, z = retract(wheel)
		assert -335 < x < 860 and 105 < z < 340, (i, x, z)
		assert z - wheel['radius'] > 60, (i, z)
	for i, nodes in enumerate(s['nodes']):
		mount = find(live, f'PlanePropMount{i}')
		assert abs(mount.translation.y - s['engineY'][i]) < 1, (i, mount.translation.y)
		axis = np.array([0, 0, 1]) @ np.array(mount.rotation.as_list())
		assert np.allclose(np.abs(axis), [1, 0, 0], atol=.01), (i, axis)
		assert find(live, nodes[2]).flags & 1 and not find(live, nodes[1]).flags & 1

	seat = find(live, 'PlaneSeat').translation
	assert np.allclose(seat.as_list(), [c.getfloat('fDriverSeatFwd'),
		c.getfloat('fDriverSeatSide'), c.getfloat('fDriverSeatZ')], atol=.001)

	#the parked reference must sit on the Nellis strip, pointing along it
	r = records[0x01000C3B]
	sub = {x['type']: value_bytes(x) for x in r['subrecords']}
	assert struct.unpack('<I', sub['NAME'])[0] == 0x01000C39
	assert int(r['flags'], 16) == 0x400 and not {'XOWN', 'SCRI'} & set(sub)
	assert struct.unpack('<II', sub['XESP']) == (0x01000CA5, 0)
	assert int(records[0x01000CA5]['flags'], 16) == 0xC00
	pose = struct.unpack('<6f', sub['DATA'])
	heading = pose[5] + math.pi / 2
	assert abs(heading - math.radians(25)) < .01, heading
	threshold = np.array([37851.0, 133100.0])
	along = np.array([math.sin(heading), math.cos(heading)])
	offset = np.array(pose[:2]) - threshold
	assert 0 < offset @ along < 1536, offset @ along
	assert abs(offset[0] * along[1] - offset[1] * along[0]) < 60
	assert 4348 < pose[2] < 4356, pose[2]
	print('rig nodes, wheel and nacelle geometry, seats and the Nellis placement passed')
	print('report:', report['source'], report['mass'], 'kg,', report['collision_parts'], 'collision parts')


if __name__ == '__main__': main()
