"""Build the wingsuit's three NIF assets from the exact exported Bip01 Spine2 pose anchors:
  1. mod/meshes/drivables/wingsuit/wingsuit_pack.nif   - wearable ARMO backpack (kSlot_Backpack), skinned to Bip01 Spine2
  2. mod/meshes/drivables/clutter/wingsuit_pack.nif    - dropped/world clutter pack with Havok collision
  3. mod/meshes/drivables/wingsuit/wingsuit_wings.nif  - deployed inflated ram-air arm-wings, leg-wing & vapour trails (spliced onto Bip01 Spine2 in flight)

usage: python3 tools/build_wingsuit_nifs.py
"""
import json
import math
import sys
from copy import deepcopy
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_hang_glider import MeshBuilder, box_shape, fresh_rig, material, set_body, shader, shape as make_nif_shape, stencil
from validate_motorcycle_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
SKELETON = ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"
CHUTE_NIF = ROOT / "mod/meshes/drivables/parachute/parachute.nif"
JOINTS_JSON = ROOT / "assets/work/wingsuit/pose_joints.json"

OUT_PACK = ROOT / "mod/meshes/drivables/wingsuit/wingsuit_pack.nif"
OUT_CLUTTER = ROOT / "mod/meshes/drivables/clutter/wingsuit_pack.nif"
OUT_WINGS = ROOT / "mod/meshes/drivables/wingsuit/wingsuit_wings.nif"

TEX_D = b"textures\\drivables\\wingsuit_d.dds"
TEX_N = b"textures\\drivables\\wingsuit_n.dds"

#UV sub-regions matching make_wingsuit_textures.py
UV_WING = (0.01, 0.01, 0.49, 0.99)
UV_PACK = (0.51, 0.01, 0.99, 0.49)
UV_LEATHER = (0.51, 0.51, 0.99, 0.77)
UV_BRASS = (0.51, 0.79, 0.74, 0.99)
UV_STEEL = (0.76, 0.79, 0.99, 0.99)


def make_trishape(name, arrays, tex_d, tex_n, double_sided=False, skinned=False):
	verts, norms, uvs, tris = arrays
	sh = shader("wingsuit")
	sh.texture_set.textures[0] = tex_d
	sh.texture_set.textures[1] = tex_n
	if skinned:
		sh.shader_flags.sf_skinned = 1
		sh.shader_flags.sf_shadow_map = 1
	props = [material("matte"), sh]
	if double_sided:
		props.append(stencil())
	s = make_nif_shape(name, verts, norms, uvs, tris, props)
	s.update_tangent_space()
	return s


def init_fnv_nif():
	data = load_nif(CHUTE_NIF)
	root = data.roots[0]
	root.name = b"Scene Root"
	root.flags = 14
	root.num_children = 0
	root.children.update_size()
	root.num_properties = 0
	root.properties.update_size()
	root.collision_object = None
	return data, root


def build_pack_mesh(center=(0.0, 0.0, 0.0), scale=1.0):
	"""Retro-military surplus wingsuit + reserve-chute backpack container in pack-local space:
	+X = right, +Y = forward (into back), +Z = up (standing actor convention, centered on upper back).
	"""
	mb = MeshBuilder()
	cx, cy, cz = center
	s = scale

	def pt(x, y, z):
		return np.array([cx + x * s, cy + y * s, cz + z * s], float)

	#main olive-drab rectangular canvas pack container (tapered slightly top-to-bottom)
	mb.add_box(pt(0, -4.2, -13.0), pt(0, -3.5, 11.5), 18.0 * s, 8.2 * s, up_hint=(0, 1, 0), uv_rect=UV_PACK)
	#upper reserve-chute flap housing (slightly proud at top)
	mb.add_box(pt(0, -5.2, 2.5), pt(0, -4.6, 13.0), 15.8 * s, 5.2 * s, up_hint=(0, 1, 0), uv_rect=UV_PACK)
	#lower main stowed-wing pouch
	mb.add_box(pt(0, -4.8, -13.5), pt(0, -4.6, 1.5), 16.4 * s, 4.8 * s, up_hint=(0, 1, 0), uv_rect=UV_PACK)

	#twin rolled stowed arm-wing canvas tubes strapped vertically along left & right flanks of the pack
	for side in (-1.0, 1.0):
		mb.add_tube(pt(side * 10.2, -3.2, -12.5), pt(side * 9.8, -2.6, 10.5), 2.7 * s, 2.4 * s, sides=10, uv_rect=UV_WING, v_repeat=1.0)
		#twin dark leather compression cinch straps around each rolled wing sleeve
		for sz in (-6.0, 4.5):
			mb.add_tube(pt(side * 10.0, -2.9, sz - 0.9), pt(side * 10.0, -2.9, sz + 0.9), 2.95 * s, 2.95 * s, sides=10, uv_rect=UV_LEATHER)
		#shoulder harness straps arching forward over shoulders & down chest
		mb.add_box(pt(side * 7.5, -1.5, 11.5), pt(side * 8.2, 7.5, 12.2), 3.0 * s, 1.1 * s, up_hint=(0, 0, 1), uv_rect=UV_LEATHER)
		mb.add_box(pt(side * 8.2, 7.5, 12.2), pt(side * 7.2, 9.2, -8.5), 3.0 * s, 1.0 * s, up_hint=(0, 1, 0), uv_rect=UV_LEATHER)
		#lower side-rib waist strap returning to lower pack
		mb.add_box(pt(side * 7.2, 8.8, -8.5), pt(side * 8.8, -2.0, -10.5), 2.4 * s, 0.9 * s, up_hint=(0, 0, 1), uv_rect=UV_LEATHER)
		#brass chest D-ring & ripcord buckle
		mb.add_box(pt(side * 7.4, 9.6, 3.8), pt(side * 7.4, 9.6, 1.4), 3.4 * s, 1.2 * s, up_hint=(0, 1, 0), uv_rect=UV_BRASS)

	#horizontal chest sternum strap + steel quick-release clasp
	mb.add_box(pt(-7.2, 9.4, 2.5), pt(7.2, 9.4, 2.5), 2.0 * s, 0.9 * s, up_hint=(0, 1, 0), uv_rect=UV_LEATHER)
	mb.add_box(pt(-1.8, 9.8, 2.5), pt(1.8, 9.8, 2.5), 2.8 * s, 1.4 * s, up_hint=(0, 1, 0), uv_rect=UV_STEEL)

	#ripcord handle on right shoulder strap (brass/red-tinted steel T-handle)
	mb.add_tube(pt(7.8, 10.2, 5.2), pt(7.8, 10.2, 7.8), 0.75 * s, 0.75 * s, sides=8, uv_rect=UV_BRASS)
	mb.add_tube(pt(6.2, 10.4, 7.8), pt(9.4, 10.4, 7.8), 0.65 * s, 0.65 * s, sides=8, uv_rect=UV_STEEL)

	return mb.to_arrays()


def build_worn_pack_nif():
	"""Build wearable ARMO backpack skinned 100% to Bip01 Spine2 in vanilla_skeleton.nif bind space."""
	skel = load_nif(SKELETON)
	#find Bip01 Spine2 world transform in vanilla_skeleton.nif
	nodes = {b.name: b for b in skel.get_global_iterator() if isinstance(b, N.NiAVObject) and b.name}
	parents = {}
	for p in nodes.values():
		if isinstance(p, N.NiNode):
			for c in p.children:
				if c and c.name:
					parents[c.name] = p.name

	def world_mat(name):
		m = nodes[name].get_transform()
		if name in parents:
			return m * world_mat(parents[name])
		return m

	s2_world = world_mat(b"Bip01 Spine2")
	#pyffi Matrix44 uses row-vector convention: translation sits in m_41, m_42, m_43
	s2_pos = np.array([s2_world.m_41, s2_world.m_42, s2_world.m_43], float)
	assert 80.0 < s2_pos[2] < 115.0, f"unexpected Bip01 Spine2 bind z={s2_pos[2]:.2f}"
	#place pack cleanly behind the player's upper back (world -Y = behind torso, +Z = up)
	pack_center = (0.0, -10.5, s2_pos[2] + 9.0)
	verts, norms, uvs, tris = build_pack_mesh(center=pack_center, scale=1.0)

	data, root = init_fnv_nif()
	#add single bone node Bip01 Spine2 with exact skeleton world transform so FNV binds it to actor's Spine2
	bone = N.NiNode()
	bone.name = b"Bip01 Spine2"
	bone.flags = 14
	bone.set_transform(s2_world)
	root.add_child(bone)

	shape = make_trishape("WingsuitPack", (verts, norms, uvs, tris), TEX_D, TEX_N, double_sided=False, skinned=True)

	si = N.BSDismemberSkinInstance()
	si.skeleton_root = root
	si.num_bones = 1
	si.bones.update_size()
	si.bones[0] = bone
	sd = N.NiSkinData()
	sd.has_vertex_weights = 1
	sd.num_bones = 1
	sd.bone_list.update_size()
	entry = sd.bone_list[0]
	entry.set_transform(s2_world.get_inverse())
	entry.num_vertices = len(verts)
	entry.vertex_weights.update_size()
	for vi in range(len(verts)):
		entry.vertex_weights[vi].index = vi
		entry.vertex_weights[vi].weight = 1.0
	si.data = sd
	shape.skin_instance = si
	root.add_child(shape)
	shape.update_skin_partition(
		maxbonesperpartition=18,
		maxbonespervertex=4,
		stripify=False,
		trianglepartmap=[0] * len(tris),
		maximize_bone_sharing=True,
	)
	for part in si.partitions:
		part.part_flag.pf_editor_visible = 1
		part.part_flag.pf_start_net_boneset = 1
	shape.update_skin_center_radius()

	OUT_PACK.parent.mkdir(parents=True, exist_ok=True)
	with OUT_PACK.open("wb") as stream:
		data.write(stream)
	print(f"wrote wearable backpack {OUT_PACK} ({len(verts)} verts, {len(tris)} tris, spine2_z={s2_pos[2]:.1f})")


def build_clutter_pack_nif():
	"""Non-skinned world/ground clutter pack resting flat on z=0 with Havok collision."""
	#rotate pack to lie flat on the ground (back face up so stencils and straps read cleanly!)
	verts, norms, uvs, tris = build_pack_mesh(center=(0.0, 0.0, 0.0), scale=1.0)
	#swap Y/Z so pack lies on its front straps with back shell facing +Z up
	flat_v = [np.array([v[0], -v[2], -v[1] + 9.5], float) for v in verts]
	flat_n = [np.array([n[0], -n[2], -n[1]], float) for n in norms]
	min_z = min(v[2] for v in flat_v)
	flat_v = [np.array([v[0], v[1], v[2] - min_z], float) for v in flat_v]

	data, root, _ = fresh_rig("WingsuitPackGO")
	root.children.update_size()
	for idx in range(len(root.children)):
		root.children[idx] = None
	root.num_children = 0
	root.children.update_size()
	shape = make_trishape("WingsuitPackGO", (flat_v, flat_n, uvs, tris), TEX_D, TEX_N, double_sided=False)
	root.add_child(shape)

	#bounding box for Havok clutter collision
	arr = np.array(flat_v)
	bmin, bmax = arr.min(axis=0), arr.max(axis=0)
	center = (bmin + bmax) * 0.5
	half = np.maximum((bmax - bmin) * 0.5, 2.0)
	set_body(root, [box_shape(center, half)], center, (0.4, 0.4, 0.4), mass=5.0)
	root.collision_object.body.havok_col_filter.layer = root.collision_object.body.havok_col_filter_copy.layer = 4  #clutter

	OUT_CLUTTER.parent.mkdir(parents=True, exist_ok=True)
	with OUT_CLUTTER.open("wb") as stream:
		data.write(stream)
	print(f"wrote clutter pack {OUT_CLUTTER} bounds=({bmin.round(1).tolist()} .. {bmax.round(1).tolist()})")
	return bmin, bmax


PANEL_SIZE = 7


def build_airfoil_wing_panel(mb, le_pts, te_pts, thickness=3.6, u_range=(0.01, 0.49), mid_pts=None):
	"""Build a closed, quilted double-surface ram-air airfoil panel between leading-edge and trailing-edge polylines.
	Adds subtle rib-cell billowing between span stations so the wings look genuinely pressurized in flight.
	"""
	n_span = len(le_pts)
	assert n_span == PANEL_SIZE
	n_chord = PANEL_SIZE
	u0, u1 = u_range

	#evaluate upper and lower airfoil surfaces with NACA-like camber + cell puff
	upper = []
	lower = []
	for si in range(n_span):
		s_frac = si / (n_span - 1)
		p_le = np.asarray(le_pts[si], float)
		p_te = np.asarray(te_pts[si], float)
		chord = p_te - p_le
		#estimate local surface up normal from span tangent x chord
		p_prev = np.asarray(le_pts[max(0, si - 1)], float)
		p_next = np.asarray(le_pts[min(n_span - 1, si + 1)], float)
		span_dir = p_next - p_prev
		up = np.cross(span_dir, chord)
		un = np.linalg.norm(up)
		up = up / un if un > 1e-6 else np.array([0.0, -1.0, 0.0])
		#ensure up points dorsally (-Y in Bip01 Spine2 local space, since +Y is belly/ventral!)
		if up[1] > 0:
			up = -up
		#taper thickness cleanly near root/tip
		t_local = thickness * (0.35 + 0.65 * math.sin(s_frac * math.pi))
		#6-cell quilted puff modulation
		cell_puff = 0.85 + 0.25 * abs(math.sin(s_frac * 6.0 * math.pi))
		row_u, row_l = [], []
		for ci in range(n_chord):
			c_frac = ci / (n_chord - 1)
			base = p_le + chord * c_frac
			if mid_pts is not None:
				base += (mid_pts[si] - (p_le + p_te) * 0.5) * (4.0 * c_frac * (1.0 - c_frac))
			#classic teardrop airfoil thickness distribution (full at 30% chord, razor thin at trailing edge)
			prof = math.sin(c_frac * math.pi) * (1.15 - 0.45 * c_frac)
			camber = 1.6 * math.sin(c_frac * math.pi)
			row_u.append(base + up * (camber + t_local * 0.68 * prof * cell_puff))
			row_l.append(base + up * (camber - t_local * 0.32 * prof * cell_puff))
		upper.append(row_u)
		lower.append(row_l)

	#emit top surface, bottom surface, and leading-edge nose cap
	for surf, flip in ((upper, False), (lower, True)):
		verts, norms, uvs, tris = [], [], [], []
		for si in range(n_span):
			su = u0 + (u1 - u0) * (si / (n_span - 1))
			for ci in range(n_chord):
				sv = 0.02 + 0.96 * (ci / (n_chord - 1))
				verts.append(surf[si][ci])
				#compute smooth vertex normal from finite differences
				s0, s1 = max(0, si - 1), min(n_span - 1, si + 1)
				c0, c1 = max(0, ci - 1), min(n_chord - 1, ci + 1)
				ds = surf[s1][ci] - surf[s0][ci]
				dc = surf[si][c1] - surf[si][c0]
				n = np.cross(ds, dc)
				if flip:
					n = -n
				ln = np.linalg.norm(n)
				norms.append(n / ln if ln > 1e-6 else np.array([0.0, -1.0 if not flip else 1.0, 0.0]))
				uvs.append((su, sv))
		for si in range(n_span - 1):
			for ci in range(n_chord - 1):
				a = si * n_chord + ci
				b = a + 1
				c = (si + 1) * n_chord + ci
				d = c + 1
				if not flip:
					tris.append((a, d, b))
					tris.append((a, c, d))
				else:
					tris.append((a, b, d))
					tris.append((a, d, c))
		mb.add(verts, norms, uvs, tris)


def move_vapour_emitter(chute_root, src_name, dst_node_name, dst_psys_name, offset_s2):
	"""Transfer a proven BSStripParticleSystem vapour trail node from a fresh parachute.nif load onto a wingsuit wingtip."""
	src = next((c for c in chute_root.children if c and c.name == src_name), None)
	if src is None:
		return None
	chute_root.remove_child(src)
	src.name = dst_node_name
	src.translation.x, src.translation.y, src.translation.z = [float(c) for c in offset_s2]
	src.rotation.set_identity()
	for child in src.children:
		if isinstance(child, N.BSStripParticleSystem):
			child.name = dst_psys_name
	return src


def add_fabric_panel(root, bones, name, mesh, phase, strength):
	node = N.NiNode()
	node.name = name.encode()
	node.flags = 14
	root.add_child(node)
	shape = make_trishape(name + "Mesh", mesh.to_arrays(), TEX_D, TEX_N, double_sided=True, skinned=True)
	node.add_child(shape)
	skin = N.NiSkinInstance()
	skin.skeleton_root = root
	skin.data = N.NiSkinData()
	skin.data.has_vertex_weights = 1
	shape.skin_instance = skin

	#both faces share the same wave, with the seams and rigid fittings on the fixed bone
	weights = [{i: 1.0 for i in range(shape.data.num_vertices)}, {}, {}, {}, {}]
	last = PANEL_SIZE - 1
	for span in range(1, last):
		for chord in range(1, PANEL_SIZE):
			flex = strength * math.sin(math.pi * span / last) * (chord / last) ** 2
			wave = phase + span * 0.65 + chord * 0.32
			start = math.floor(wave)
			blend = wave - start
			for face in (0, PANEL_SIZE ** 2):
				i = face + PANEL_SIZE * span + chord
				weights[0][i] = 1 - flex
				weights[1 + start % 4][i] = flex * (1 - blend)
				weights[1 + (start + 1) % 4][i] = flex * blend
	for bone, influences in zip(bones, weights):
		shape.add_bone(bone, {i: w for i, w in influences.items() if w > 1e-7})
	shape.update_bind_position()
	shape.update_skin_partition(maxbonesperpartition=18, maxbonespervertex=4, stripify=False)
	shape.update_skin_center_radius()


def build_deployed_wings_nif():
	"""Build deployed inflated ram-air wingsuit NIF in Bip01 Spine2 local coordinates,
	fitted directly to pose_joints.json from build_wingsuit_pose_kf.py.
	In Bip01 Spine2 local space:
	  +X = toward head/forward, -X = toward pelvis/feet/aft
	  +Y = ventral (belly/chest), -Y = dorsal (back)
	  +Z = left wing, -Z = right wing
	"""
	joints = json.loads(JOINTS_JSON.read_text())["spine2_local"]

	def j(name):
		return np.array(joints[name], float)

	data, root = init_fnv_nif()

	bones = []
	for name in (b"DrvSuitFixed", b"DrvSuitRipple0", b"DrvSuitRipple1", b"DrvSuitRipple2", b"DrvSuitRipple3"):
		bone = N.NiNode()
		bone.name = name
		bone.flags = 14
		root.add_child(bone)
		bones.append(bone)

	for side, sign, node_name in (("L", 1.0, "WingsuitWingL"), ("R", -1.0, "WingsuitWingR")):
		mb = MeshBuilder()
		sh = j(f"Bip01 {side} UpperArm")
		el = j(f"Bip01 {side} Forearm")
		wr = j(f"Bip01 {side} Hand")
		fi = j(f"Bip01 {side} Finger1")
		th = j(f"Bip01 {side} Thigh")
		ca = j(f"Bip01 {side} Calf")

		#leading edge runs along shoulder -> elbow -> wrist -> wingtip slightly past fingertips
		tip = fi + np.array([-2.0, 0.0, sign * 7.0])
		le_ctrl = [
			sh + np.array([2.5, -1.5, -sign * 2.0]),
			sh * 0.45 + el * 0.55 + np.array([1.5, -1.2, 0.0]),
			el + np.array([1.0, -1.0, 0.0]),
			el * 0.45 + wr * 0.55 + np.array([0.5, -0.8, 0.0]),
			wr + np.array([0.0, -0.5, 0.0]),
			fi + np.array([-0.5, -0.2, sign * 2.0]),
			tip,
		]
		#trailing edge sweeps cleanly from mid-thigh/ribcage out to the swept wingtip
		te_ctrl = [
			th + np.array([-6.0, -1.0, sign * 2.0]),
			th * 0.6 + ca * 0.4 + np.array([4.0, -1.5, sign * 5.0]),
			np.array([-28.0, 1.0, sign * 21.0]),
			np.array([-26.0, 0.5, sign * 28.0]),
			np.array([-23.0, 0.8, sign * 35.5]),
			np.array([-20.0, 1.2, sign * 42.5]),
			tip + np.array([-3.5, 0.4, -sign * 1.5]),
		]
		#order span stations so cross(span, chord) points dorsally consistently
		if sign < 0:
			le_ctrl = list(reversed(le_ctrl))
			te_ctrl = list(reversed(te_ctrl))
		build_airfoil_wing_panel(mb, le_ctrl, te_ctrl, thickness=4.4, u_range=(UV_WING[0], UV_WING[2]))

		#shoulder ram-air intake scoop cuff at wing root
		mb.add_box(sh + np.array([2.0, -2.8, -sign * 1.0]), sh + np.array([-6.5, -2.5, sign * 5.0]), 5.2, 3.4, up_hint=(0, -1, 0), uv_rect=UV_PACK)

		add_fabric_panel(root, bones, node_name, mb, 0.0 if side == "L" else 1.35, 1.0)

	#2. Center leg-wing stretched smoothly between the spread thighs, calves & ankles
	leg_mb = MeshBuilder()
	l_th, r_th = j("Bip01 L Thigh"), j("Bip01 R Thigh")
	l_ca, r_ca = j("Bip01 L Calf"), j("Bip01 R Calf")
	l_ft, r_ft = j("Bip01 L Foot"), j("Bip01 R Foot")
	n_leg = PANEL_SIZE
	leg_le, leg_mid, leg_te = [], [], []
	for i in range(n_leg):
		t = i / (n_leg - 1)
		p_le = r_th * (1.0 - t) + l_th * t + np.array([2.0, 0.5, 0.0])
		p_te = r_ft * (1.0 - t) + l_ft * t + np.array([1.5, -0.5, 0.0])
		#subtle trailing-edge scallop curve for aerodynamic look
		p_te = p_te + np.array([3.5 * math.sin(t * math.pi), -1.2 * math.sin(t * math.pi), 0.0])
		leg_le.append(p_le)
		leg_mid.append(r_ca * (1.0 - t) + l_ca * t)
		leg_te.append(p_te)
	build_airfoil_wing_panel(leg_mb, leg_le, leg_te, thickness=3.0, u_range=(0.05, 0.45), mid_pts=leg_mid)

	#streamlined dorsal airfoil spine fairing connecting pack smoothly to the wings
	leg_mb.add_box(np.array([12.0, -7.2, 0.0]), np.array([-22.0, -5.8, 0.0]), 14.5, 5.2, up_hint=(0, -1, 0), uv_rect=UV_PACK)
	add_fabric_panel(root, bones, "WingsuitLegWing", leg_mb, 2.7, 0.65)

	#3. Twin wingtip vapour trails cloned from parachute.nif
	if CHUTE_NIF.is_file():
		chute = load_nif(CHUTE_NIF)
		croot = chute.roots[0]
		l_tip = j("Bip01 L Finger1") + np.array([-4.0, 0.0, 7.0])
		r_tip = j("Bip01 R Finger1") + np.array([-4.0, 0.0, -7.0])
		for src_n, dn, pn, pos in (
			(b"ChuteWindL", b"WingsuitWindL", b"WingsuitVapourL", l_tip),
			(b"ChuteWindR", b"WingsuitWindR", b"WingsuitVapourR", r_tip),
		):
			vnode = move_vapour_emitter(croot, src_n, dn, pn, pos)
			if vnode is not None:
				root.add_child(vnode)

	OUT_WINGS.parent.mkdir(parents=True, exist_ok=True)
	with OUT_WINGS.open("wb") as stream:
		data.write(stream)
	print(f"wrote deployed wingsuit airfoil {OUT_WINGS}")


def main():
	build_worn_pack_nif()
	bmin, bmax = build_clutter_pack_nif()
	build_deployed_wings_nif()
	report = {
		"pack_go_min": [round(float(x), 2) for x in bmin],
		"pack_go_max": [round(float(x), 2) for x in bmax],
	}
	(ROOT / "assets/work/wingsuit/build_report.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
	main()
