#!/usr/bin/env python3
"""Build Rideable Bighorner (drvbighorner) and Pack Brahmin Mount (drvbrahmin) skeletons, saddles, and complete KF packs."""
import configparser
import json
import math
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

sys.path.insert(0, str(Path(__file__).resolve().parent))
from add_creature_mount_records import CREATURES
from saddle_fit import Hide, follow, half_width, refit, skin_to, strap_round, vertex_normals
from validate_motorcycle_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
BSA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa")
HORSE_NIF = ROOT / "mod/meshes/drivables/hap_horse/horse_creature.nif"
CHUTE_NIF = ROOT / "mod/meshes/drivables/parachute/parachute.nif"

OUT_BIGHORNER = ROOT / "mod/meshes/creatures/drvbighorner"
OUT_BRAHMIN = ROOT / "mod/meshes/creatures/drvbrahmin"

HORSE_SKELETON = ROOT / "mod/meshes/drivables/hap_horse/skeleton.nif"
HORSE_NODE = b"DrvHorseSaddle"
HORSE_PROFILE = "Vehicle21"
RIGID_BONE = b"Bip01 Spine1"
LEAD_SHAPE = b"Tether Lead"
#the rein's head, middle and far end, as HorseTethers finds them
LEAD_BONES = (b"Reins_Bn_Head_L", b"Reins_Bn_Neck_L", b"Reins_Bn_Hand_L")
FIT_REPORT = ROOT / "tools/creature_mount_fit.json"
#the record draws the animal this much larger than its model, the rider stays his own size
SCALE = {c["edid"].lower(): c["scale"] for c in CREATURES}
#where the horse's rider stands to mount: out from the seat and behind it, as the rider clips have it
STAND_SIDE = 37.0
STAND_BACK = 5.6
STAND_DOWN = 106.0
STOW_BACK = 6.0
STOW_UP = 9.5
PELVIS = b"Bip01 Pelvis"
SPINE = b"Bip01 Spine1"


def extract_bsa_prefix(prefix: str, dst_dir: Path, skip_names: set[str] | None = None):
	"""Extract all files under prefix (e.g. 'meshes\\creatures\\nvbighorner') from Fallout - Meshes.bsa."""
	prefix_l = prefix.lower().rstrip("\\")
	skip = {s.lower() for s in (skip_names or ())}
	dst_dir.mkdir(parents=True, exist_ok=True)
	count = 0
	with BSA.open("rb") as f:
		hdr = f.read(36)
		_, _, off, arch_flags, folder_cnt, _, _, file_name_len, _ = struct.unpack("<4s8I", hdr)
		default_comp = bool(arch_flags & 0x4)
		embed_names = bool(arch_flags & 0x100)
		f.seek(off)
		folders = [struct.unpack("<QII", f.read(16)) for _ in range(folder_cnt)]
		entries = []
		for _, cnt, _ in folders:
			nlen = struct.unpack("<B", f.read(1))[0]
			fname = f.read(nlen).rstrip(b"\0").decode("latin1")
			for _ in range(cnt):
				_, sz, doff = struct.unpack("<QII", f.read(16))
				entries.append((fname, sz, doff))
		names_blob = f.read(file_name_len).split(b"\0")
		for i, (fname, sz, doff) in enumerate(entries):
			fl = fname.lower()
			if fl != prefix_l and not fl.startswith(prefix_l + "\\"):
				continue
			rel_folder = fname[len(prefix_l):].lstrip("\\")
			file_name = names_blob[i].decode("latin1")
			if file_name.lower() in skip:
				continue
			comp = default_comp ^ bool(sz & (1 << 30))
			raw_sz = sz & 0x3FFFFFFF
			f.seek(doff)
			raw = f.read(raw_sz)
			if embed_names:
				el = raw[0]
				raw = raw[1 + el:]
			if comp:
				raw = zlib.decompress(raw[4:])
			out_path = dst_dir / rel_folder.replace("\\", "/") / file_name
			out_path.parent.mkdir(parents=True, exist_ok=True)
			out_path.write_bytes(raw)
			count += 1
	return count


def world_mat44(skel_data, bone_name: bytes) -> N.Matrix44:
	nodes = {b.name: b for b in skel_data.get_global_iterator() if isinstance(b, N.NiAVObject) and b.name}
	parents = {}
	for p in nodes.values():
		if isinstance(p, N.NiNode):
			for c in p.children:
				if c and c.name:
					parents[c.name] = p.name

	def chain(name):
		m = nodes[name].get_transform()
		if name in parents:
			return m * chain(parents[name])
		return m

	return chain(bone_name)


def make_saddle_world_m44(pos):
	"""Return pyffi Matrix44 with DrvHorseSaddle's exact world orientation (X=+Z up, Y=+Y fwd, Z=-X left)."""
	m = N.Matrix44()
	m.set_identity()
	m.m_11, m.m_12, m.m_13 = 0.0, 0.0, 1.0
	m.m_21, m.m_22, m.m_23 = 0.0, 1.0, 0.0
	m.m_31, m.m_32, m.m_33 = -1.0, 0.0, 0.0
	m.m_41, m.m_42, m.m_43 = float(pos[0]), float(pos[1]), float(pos[2])
	return m


def splice_saddle_bone(skel_path: Path, saddle_name: bytes, world_pos):
	data = load_nif(skel_path)
	spine1 = next(
		(b for b in data.get_global_iterator() if isinstance(b, N.NiNode) and b.name == b"Bip01 Spine1"),
		None,
	)
	assert spine1 is not None, f"Bip01 Spine1 missing in {skel_path}"
	s1_world = world_mat44(data, b"Bip01 Spine1")
	target_world = make_saddle_world_m44(world_pos)
	local_m = target_world * s1_world.get_inverse()

	keep = [c for c in spine1.children if c is not None and c.name != saddle_name]
	saddle = N.NiNode()
	saddle.name = saddle_name
	saddle.flags = 14
	saddle.set_transform(local_m)
	keep.append(saddle)
	spine1.num_children = len(keep)
	spine1.children.update_size()
	for idx, c in enumerate(keep):
		spine1.children[idx] = c

	check = saddle.get_transform() * s1_world
	err = math.hypot(check.m_41 - world_pos[0], check.m_42 - world_pos[1], check.m_43 - world_pos[2])
	assert err < 1e-3, f"saddle transform error {err}"
	with skel_path.open("wb") as f:
		data.write(f)
	print(f"spliced {saddle_name.decode()} into {skel_path.name} at world ({check.m_41:.1f}, {check.m_42:.1f}, {check.m_43:.1f})")


def body_hide(body_nif: Path, shape_name: bytes, scale: float = 1.0) -> Hide:
	data = load_nif(body_nif)
	sh = next(b for b in data.roots[0].tree() if isinstance(b, N.NiTriShape) and b.name == shape_name)
	pts = np.array([[v.x, v.y, v.z] for v in sh.data.vertices], dtype=float)
	pts += np.array([sh.translation.x, sh.translation.y, sh.translation.z], dtype=float)
	return Hide(pts * scale, np.array([[t.v_1, t.v_2, t.v_3] for t in sh.data.triangles]))


def hide_skin(body_nif: Path, shape_name: bytes):
	"""the body's skin: where each vertex is and the bones that carry it"""
	data = load_nif(body_nif)
	sh = next(b for b in data.roots[0].tree() if isinstance(b, N.NiTriShape) and b.name == shape_name)
	pts = np.array([[v.x, v.y, v.z] for v in sh.data.vertices], dtype=float)
	pts += np.array([sh.translation.x, sh.translation.y, sh.translation.z], dtype=float)
	tris = np.array([[t.v_1, t.v_2, t.v_3] for t in sh.data.triangles])
	#flat hair strips on the centre line are not hide
	tris = tris[np.abs(pts[tris][:, :, 0]).max(1) > 0.05]
	bones = [b.name for b in sh.skin_instance.bones]
	return pts, tris, [{bones[bone]: weight for bone, weight in vw} for vw in sh.get_vertex_weights()]


def horse_seat():
	"""where the horse's rider sits: its saddle node plus the profile's rider trim"""
	node = world_mat44(load_nif(HORSE_SKELETON), HORSE_NODE)
	cfg = configparser.ConfigParser(interpolation=None, strict=False)
	cfg.read(ROOT / "config/NewVegasDrivables.ini", encoding="utf-8")
	horse = cfg[HORSE_PROFILE]
	trim = [horse.getfloat(k, fallback=0.0) for k in ("fRiderSideOffset", "fRiderFwdOffset", "fRiderZOffset")]
	return np.array([node.m_41, node.m_42, node.m_43], dtype=float) + np.array(trim)


def hindquarters(skel_path: Path, scale: float):
	"""the pelvis bone and the axes the game reads off it: toward the spine, and square up from that"""
	skel = load_nif(skel_path)
	at = lambda name: np.array([getattr(world_mat44(skel, name), k) for k in ("m_41", "m_42", "m_43")]) * scale
	pelvis, spine = at(PELVIS), at(SPINE)
	fwd = (spine - pelvis) / np.linalg.norm(spine - pelvis)
	right = np.array([fwd[1], -fwd[0], 0.0])
	right /= np.linalg.norm(right)
	return pelvis, fwd, np.cross(right, fwd)


def refit_saddle(body_nif: Path, body_shape: bytes, seat_y: tuple[float, float], scale: float):
	"""the horse's saddle laid on another animal as the game draws it, and the rider's seat point on it

	the fit is made at the rider's size against the hide at its drawn size, then handed back in the model's own units"""
	horse_data = load_nif(HORSE_NIF)
	src_shape = next(b for b in horse_data.roots[0].tree() if isinstance(b, N.NiTriShape) and b.name == b"Saddle")
	g = src_shape.data
	vs = np.array([[v.x, v.y, v.z] for v in g.vertices], dtype=float)
	norms = np.array([[n.x, n.y, n.z] for n in g.normals], dtype=float)
	uvs = np.array([[uv.u, uv.v] for uv in g.uv_sets[0]], dtype=float)
	cols = np.array([[c.r, c.g, c.b, c.a] for c in g.vertex_colors], dtype=float)
	tris = np.array([[t.v_1, t.v_2, t.v_3] for t in g.triangles])
	body = next(b for b in horse_data.roots[0].tree() if isinstance(b, N.NiTriShape) and b.name == b"Horse Body")
	horse = Hide(np.array([[v.x, v.y, v.z] for v in body.data.vertices], dtype=float),
		np.array([[t.v_1, t.v_2, t.v_3] for t in body.data.triangles]))
	hide = body_hide(body_nif, body_shape, scale)
	seat = horse_seat()
	fit_v, fit_n, fit_t, (fit_uv, fit_col), kind, mount_node, report = refit(
		vs, norms, tris, [uvs, cols], horse, hide, seat, seat_y)
	#leather lying on the hide moves with it, the seat and irons stay rigid on the spine
	ride = follow(fit_v, kind, hide)
	#the rider steps down beside the body with the room he has beside the horse
	wider = half_width(hide, mount_node, STAND_BACK) - half_width(horse, seat, STAND_BACK)
	report["scale"] = scale
	report["stand"] = {"side": round(STAND_SIDE + max(0.0, wider), 2),
		"down": round(STAND_DOWN + float(mount_node[2] - seat[2]), 2)}
	#a bound body rides the rump as it does on the horse: as far behind the saddle and as deep in the hide
	pelvis, fwd, up = hindquarters(HORSE_SKELETON, 1.0)
	on_horse = pelvis - fwd * STOW_BACK + up * STOW_UP
	behind = vs[:, 1].min() - on_horse[1]
	sunk = horse.top(on_horse[1]) - on_horse[2]
	pelvis, fwd, up = hindquarters(body_nif.parent / "skeleton.nif", scale)
	y = fit_v[:, 1].min() - behind
	rest = np.array([0.0, y, hide.top(y) - sunk]) - pelvis
	report["stow"] = {"back": round(float(-(rest @ fwd)), 2), "up": round(float(rest @ up), 2),
		"behind_saddle": round(float(behind), 2), "sunk": round(float(sunk), 2)}
	fit_v = fit_v / scale
	mount_node = mount_node / scale
	skin = skin_to(fit_v, ride, RIGID_BONE, *hide_skin(body_nif, body_shape))
	report["riding_hide"] = int((ride > 0.5).sum())
	return horse_data, src_shape, fit_v, fit_n, fit_t, fit_uv, fit_col, skin, mount_node, report


def lead_rope(body_nif: Path, body_shape: bytes, skel_path: Path, horse_data, neck: bytes, head: bytes):
	"""the horse's lead rein hung from a strap round this animal's neck, and where its three bones go"""
	rope = next(b for b in horse_data.roots[0].tree() if isinstance(b, N.NiTriShape) and b.name == LEAD_SHAPE)
	g = rope.data
	vs = np.array([[v.x, v.y, v.z] for v in g.vertices], dtype=float)
	uvs = np.array([[uv.u, uv.v] for uv in g.uv_sets[0]], dtype=float)
	cols = np.array([[c.r, c.g, c.b, c.a] for c in g.vertex_colors], dtype=float)
	tris = np.array([[t.v_1, t.v_2, t.v_3] for t in g.triangles])
	reins = [b.name for b in rope.skin_instance.bones]
	skin = [{reins[bone]: weight for bone, weight in vw} for vw in rope.get_vertex_weights()]

	horse_skel = load_nif(HORSE_SKELETON)
	skel = load_nif(skel_path)
	pts, hide_tris, hide_weights = hide_skin(body_nif, body_shape)
	at = lambda name: np.array([getattr(world_mat44(skel, name), k) for k in ("m_41", "m_42", "m_43")])
	strap_v, strap_t, strap_uv, knot = strap_round(pts, hide_tris, at(neck), at(head), 0.5, np.array([-0.8, 0.0, -0.6]))
	#outward faces
	ring = strap_v.reshape(-1, 4, 3).mean(1)
	for i, (i0, i1, i2) in enumerate(strap_t):
		centre = strap_v[[i0, i1, i2]].mean(0)
		core = ring[min(i0, i1, i2) // 4]
		if np.cross(strap_v[i1] - strap_v[i0], strap_v[i2] - strap_v[i0]) @ (centre - core) < 0:
			strap_t[i] = (i0, i2, i1)
	#the strap wears the rein's leather: its length along u, its width across v
	per_unit = (uvs[:, 0].max() - uvs[:, 0].min()) / np.linalg.norm(vs[uvs[:, 0].argmax()] - vs[uvs[:, 0].argmin()])
	strap_uv = np.c_[uvs[:, 0].min() + strap_uv[:, 0] * per_unit, uvs[:, 1].min() + strap_uv[:, 1] * (uvs[:, 1].max() - uvs[:, 1].min())]

	bit = world_mat44(horse_skel, LEAD_BONES[0])
	shift = knot - np.array([bit.m_41, bit.m_42, bit.m_43])
	bones = {}
	for name in LEAD_BONES:
		m = world_mat44(horse_skel, name)
		m.m_41, m.m_42, m.m_43 = m.m_41 + shift[0], m.m_42 + shift[1], m.m_43 + shift[2]
		bones[name] = m
	strap_skin = skin_to(strap_v, np.ones(len(strap_v)), RIGID_BONE, pts, hide_tris, hide_weights)
	verts = np.vstack([vs + shift, strap_v])
	faces = np.vstack([tris, strap_t + len(vs)])
	return {
		"shape": rope, "name": LEAD_SHAPE.decode(), "hidden": True,
		"v": verts, "n": vertex_normals(verts, faces), "t": faces,
		"uv": np.vstack([uvs, strap_uv]), "col": np.vstack([cols, np.repeat(cols[:1], len(strap_v), 0)]),
		"skin": skin + strap_skin,
	}, bones, {"knot": [round(float(x), 3) for x in knot], "vertices": len(verts)}


def splice_lead_bones(skel_path: Path, bones: dict, parents: dict):
	"""the rein's bones hung in a skeleton at the world places given"""
	data = load_nif(skel_path)
	nodes = {b.name: b for b in data.get_global_iterator() if isinstance(b, N.NiNode)}
	for name, world in bones.items():
		parent = nodes[parents[name]]
		keep = [c for c in parent.children if c is not None and c.name != name]
		node = N.NiNode()
		node.name = name
		node.flags = 14
		node.set_transform(world * world_mat44(data, parent.name).get_inverse())
		keep.append(node)
		parent.num_children = len(keep)
		parent.children.update_size()
		for idx, c in enumerate(keep):
			parent.children[idx] = c
	with skel_path.open("wb") as f:
		data.write(f)


def write_tack_nif(skel_path: Path, out_path: Path, horse_data, parts):
	"""a minimal nif holding Scene Root, the bones the tack rides on and each part skinned to them"""
	skel_data = load_nif(skel_path)
	names = [RIGID_BONE] + sorted({b for part in parts for bones in part["skin"] for b in bones} - {RIGID_BONE})
	root = horse_data.roots[0]
	root.name = b"Scene Root"
	root.flags = 14
	root.collision_object = None
	root.num_properties = 0
	root.properties.update_size()
	root.num_extra_data_list = 0
	root.extra_data_list.update_size()

	nodes = {}
	for name in names:
		bone = N.NiNode()
		bone.name = name
		bone.flags = 14
		bone.set_transform(world_mat44(skel_data, name))
		nodes[name] = bone

	for part in parts:
		shape, skin = part["shape"], part["skin"]
		shape.name = part["name"].encode("ascii")
		shape.flags = 15 if part["hidden"] else 14
		shape.translation.x = 0.0
		shape.translation.y = 0.0
		shape.translation.z = 0.0
		shape.rotation.set_identity()
		shape.scale = 1.0
		g = shape.data
		g.num_vertices = len(part["v"])
		g.vertices.update_size()
		g.normals.update_size()
		g.uv_sets.update_size()
		g.vertex_colors.update_size()
		g.tangents.update_size()
		g.bitangents.update_size()
		for i in range(len(part["v"])):
			g.vertices[i].x, g.vertices[i].y, g.vertices[i].z = (float(c) for c in part["v"][i])
			g.normals[i].x, g.normals[i].y, g.normals[i].z = (float(c) for c in part["n"][i])
			g.uv_sets[0][i].u, g.uv_sets[0][i].v = float(part["uv"][i][0]), float(part["uv"][i][1])
			c = g.vertex_colors[i]
			c.r, c.g, c.b, c.a = (float(x) for x in part["col"][i])
		g.set_triangles([tuple(int(i) for i in t) for t in part["t"]])
		g.update_center_radius()
		shape.update_tangent_space()

		used = [n for n in names if any(n in bones for bones in skin)]
		si = N.NiSkinInstance()
		si.skeleton_root = root
		si.num_bones = len(used)
		si.bones.update_size()
		sd = N.NiSkinData()
		sd.has_vertex_weights = 1
		sd.num_bones = len(used)
		sd.bone_list.update_size()
		for bi, name in enumerate(used):
			si.bones[bi] = nodes[name]
			entry = sd.bone_list[bi]
			entry.set_transform(nodes[name].get_transform().get_inverse())
			carried = [(vi, bones[name]) for vi, bones in enumerate(skin) if name in bones]
			entry.num_vertices = len(carried)
			entry.vertex_weights.update_size()
			for slot, (vi, weight) in enumerate(carried):
				entry.vertex_weights[slot].index = vi
				entry.vertex_weights[slot].weight = float(weight)
		si.data = sd
		shape.skin_instance = si

	children = list(nodes.values()) + [part["shape"] for part in parts]
	root.num_children = len(children)
	root.children.update_size()
	for i, child in enumerate(children):
		root.children[i] = child

	for part in parts:
		part["shape"].update_skin_partition(
			maxbonesperpartition=18,
			maxbonespervertex=4,
			stripify=False,
			maximize_bone_sharing=True,
		)
		part["shape"].update_skin_center_radius()

	with out_path.open("wb") as f:
		horse_data.write(f)


def make_backward_kf(src_path: Path, dst_path: Path, new_name: bytes):
	"""Clone a looping locomotion KF as Backward, keeping valid [start..end] text keys and negating Bip01 Y travel."""
	data = load_nif(src_path)
	seq = data.roots[0]
	seq.name = new_name
	for cb in seq.controlled_blocks:
		if cb.get_node_name() != b"Bip01":
			continue
		interp = cb.interpolator
		kd = getattr(interp, "data", None) if interp else None
		if kd and getattr(kd, "translations", None) and kd.translations.keys:
			y0 = kd.translations.keys[0].value.y
			for k in kd.translations.keys:
				k.value.y = y0 - (k.value.y - y0)
	dst_path.parent.mkdir(parents=True, exist_ok=True)
	with dst_path.open("wb") as f:
		data.write(f)


def clone_kf_renamed(src_path: Path, dst_path: Path, new_name: bytes, freq: float = 1.0, zero_root: bool = False, clamp: bool = False, bare_text_keys: bool = False):
	data = load_nif(src_path)
	seq = data.roots[0]
	seq.name = new_name
	seq.frequency = freq
	if clamp:
		seq.cycle_type = N.CycleType.CYCLECLAMP
	if zero_root:
		for cb in seq.controlled_blocks:
			if cb.get_node_name() == b"Bip01":
				interp = cb.interpolator
				kd = getattr(interp, "data", None) if interp else None
				if kd and getattr(kd, "translations", None) and kd.translations.keys:
					for k in kd.translations.keys:
						k.value.x = 0.0
						k.value.y = 0.0
	if bare_text_keys and getattr(seq, "text_keys", None):
		tk = seq.text_keys
		tk.num_text_keys = 2
		tk.text_keys.update_size()
		tk.text_keys[0].time = seq.start_time
		tk.text_keys[0].value = b"start"
		tk.text_keys[1].time = seq.stop_time
		tk.text_keys[1].value = b"end"
	dst_path.parent.mkdir(parents=True, exist_ok=True)
	with dst_path.open("wb") as f:
		data.write(f)


def clone_special_idle(src_path: Path, dst_path: Path, new_name: bytes, zero_root: bool = False):
	data = load_nif(src_path)
	seq = data.roots[0]
	seq.name = new_name
	if zero_root:
		#the ride moves the body, a clip played over a stride keeps its lunge out of the root
		for cb in seq.controlled_blocks:
			if cb.get_node_name() != b"Bip01":
				continue
			kd = getattr(cb.interpolator, "data", None) if cb.interpolator else None
			if kd and getattr(kd, "translations", None) and kd.translations.keys:
				for k in kd.translations.keys:
					k.value.x = 0.0
					k.value.y = 0.0
	tk = seq.text_keys
	#an attack clip's hit key stays out, the mount lands the blow itself
	kept = [(k.time, bytes(k.value)) for k in tk.text_keys if bytes(k.value).strip().lower() != b"hit"]
	tk.num_text_keys = len(kept)
	tk.text_keys.update_size()
	for key, (time, value) in zip(tk.text_keys, kept):
		key.time = time
		key.value = value
	dst_path.parent.mkdir(parents=True, exist_ok=True)
	with dst_path.open("wb") as f:
		data.write(f)


def build_creature(
	name: str,
	bsa_prefix: str,
	out_dir: Path,
	body_nif: str,
	body_shape: bytes,
	saddle_name: bytes,
	neck_bone: bytes,
	head_bone: bytes,
	seat_y: tuple[float, float],
	saddle_mesh_name: str,
	fast_subdir: str,
	include_jump: bool,
	skip_files: set[str],
	horn: tuple[str, str, bytes] | None = None,
	horn_run: tuple[str, str, bytes] | None = None,
):
	n = extract_bsa_prefix(bsa_prefix, out_dir, skip_names=skip_files)
	print(f"\n=== {name}: extracted {n} vanilla files into {out_dir} ===")

	skel = out_dir / "skeleton.nif"
	horse_data, src_shape, fit_v, fit_n, fit_t, fit_uv, fit_col, skin, mount_node, report = refit_saddle(
		out_dir / body_nif, body_shape, seat_y, SCALE[out_dir.name])
	splice_saddle_bone(skel, saddle_name, mount_node)
	lead, lead_bones, lead_report = lead_rope(out_dir / body_nif, body_shape, skel, horse_data, neck_bone, head_bone)
	splice_lead_bones(skel, lead_bones, dict(zip(LEAD_BONES, (head_bone, neck_bone, RIGID_BONE))))
	write_tack_nif(skel, out_dir / saddle_mesh_name, horse_data, [
		{"shape": src_shape, "name": f"{saddle_name.decode()}Mesh", "hidden": False,
			"v": fit_v, "n": fit_n, "t": fit_t, "uv": fit_uv, "col": fit_col, "skin": skin},
		lead,
	])
	report["lead"] = lead_report
	report["node"] = [round(float(v), 3) for v in mount_node]
	print(f"{name} saddle: {json.dumps(report)}")

	fwd = out_dir / "locomotion/mtforward.kf"
	fast = out_dir / fast_subdir / "mtfastforward.kf" if fast_subdir else out_dir / "mtfastforward.kf"
	assert fwd.is_file() and fast.is_file(), f"missing base locomotion KFs for {name}"

	make_backward_kf(fwd, out_dir / "locomotion/mtbackward.kf", b"Backward")
	clone_kf_renamed(fwd, out_dir / "locomotion/mtleft.kf", b"Left")
	clone_kf_renamed(fwd, out_dir / "locomotion/mtright.kf", b"Right")

	fast_dir = fast.parent
	clone_kf_renamed(fast, fast_dir / "mtfastleft.kf", b"FastLeft")
	clone_kf_renamed(fast, fast_dir / "mtfastright.kf", b"FastRight")
	clone_kf_renamed(fast, fast_dir / "mtfastbackward.kf", b"FastBackward", freq=1.18)
	clone_kf_renamed(fast, out_dir / "mtdodgeleft.kf", b"DodgeLeft", freq=1.18)
	clone_kf_renamed(fast, out_dir / "mtdodgeright.kf", b"DodgeRight", freq=1.18)

	if include_jump:
		for old in ("jumpstart.kf", "jumploop.kf", "jumpland.kf"):
			p = out_dir / old
			if p.exists():
				p.unlink()
		clone_kf_renamed(fast, out_dir / "mtjumpstart.kf", b"JumpStart", freq=1.25, zero_root=True, clamp=True, bare_text_keys=True)
		clone_kf_renamed(fast, out_dir / "mtjumploop.kf", b"JumpLoop", freq=0.75, zero_root=True, clamp=False, bare_text_keys=True)
		clone_kf_renamed(fast, out_dir / "mtjumpland.kf", b"JumpLand", freq=1.20, zero_root=True, clamp=True, bare_text_keys=True)

	if horn:
		clone_special_idle(out_dir / horn[0], out_dir / horn[1], horn[2])
	if horn_run:
		clone_special_idle(out_dir / horn_run[0], out_dir / horn_run[1], horn_run[2], zero_root=True)

	kfs = sorted(p.relative_to(out_dir).as_posix() for p in out_dir.rglob("*.kf"))
	print(f"{name}: {len(kfs)} KFs ready")
	return report


def main():
	fits = {}
	fits["drvbighorner"] = build_creature(
		name="Bighorner",
		bsa_prefix="meshes\\creatures\\nvbighorner",
		out_dir=OUT_BIGHORNER,
		body_nif="nvbighorner.nif",
		body_shape=b"objBighorner1:0",
		saddle_name=b"DrvBighornerSaddle",
		neck_bone=b"Bip01 Neck",
		head_bone=b"Bip01 Head",
		seat_y=(-4.0, 6.0),
		saddle_mesh_name="bighorner_saddle.nif",
		fast_subdir="locomotion",
		include_jump=True,
		skip_files=set(),
		horn=("h2hattackpower.kf", "idleanims/mtspecialidle_headbutt.kf", b"SpecialIdle_HeadButt"),
		horn_run=("h2hattackforwardpower.kf", "idleanims/mtspecialidle_headbuttrun.kf", b"SpecialIdle_HeadButtRun"),
	)
	fits["drvbrahmin"] = build_creature(
		name="Brahmin",
		bsa_prefix="meshes\\creatures\\brahmin",
		out_dir=OUT_BRAHMIN,
		body_nif="brahmin.nif",
		body_shape=b"Brahmin",
		saddle_name=b"DrvBrahminSaddle",
		neck_bone=b"Bip01 Neck3L",
		head_bone=b"Bip01 HeadL",
		seat_y=(-16.0, -6.0),
		saddle_mesh_name="brahmin_saddle.nif",
		fast_subdir="",
		include_jump=False,
		skip_files={"brahminpack.nif", "brahminwaterskins.nif", "brahminlincoln.nif", "lamp.nif"},
	)
	FIT_REPORT.write_text(json.dumps(fits, indent="\t") + "\n", encoding="utf-8")


if __name__ == "__main__":
	main()
