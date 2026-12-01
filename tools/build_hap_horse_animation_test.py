import argparse
import json
import math
from io import BytesIO
from pathlib import Path

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SOURCE_ROOT = ROOT / "assets/work/hap-horse-spike"
SHAPE_NAMES = {
	b"Horse Body",
	b"Horse Eyes",
	b"Horse Mane1",
	b"Horse Tail",
	b"Saddle",
	b"Reins Head",
	b"Tether Lead",
}
ANIMATIONS = (
	("HAP_Horse_Idle.kf", "horse_idle.nif"),
	("HAP_Horse_Walk_IP.kf", "horse_walk.nif"),
)
FLOAT_MAX = 3.4028234663852886e38


def read_nif(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def named_nodes(data):
	result = {}
	for block in data.get_global_iterator():
		if not isinstance(block, NifFormat.NiNode) or not block.name:
			continue
		if block.name in result:
			raise RuntimeError(f"duplicate skeleton node: {block.name!r}")
		result[block.name] = block
	return result


def append_children(root, children):
	old_count = len(root.children)
	root.num_children = old_count + len(children)
	root.children.update_size()
	for index, child in enumerate(children, old_count):
		root.children[index] = child


def matrix_values(matrix):
	return tuple(value for row in matrix.as_list() for value in row)


def maximum_matrix_difference(first, second):
	return max(abs(left - right) for left, right in zip(
		matrix_values(first), matrix_values(second)))


def animated_names(sequence):
	names = tuple(block.node_name for block in sequence.controlled_blocks)
	if len(names) != len(set(names)):
		raise RuntimeError("animation contains duplicate controlled nodes")
	return names


def remap_shapes(model_data, skeleton_data, root, nodes):
	model_root = model_data.roots[0]
	shapes = [
		child for child in model_root.children
		if isinstance(child, NifFormat.NiTriShape) and child.name in SHAPE_NAMES
	]
	if {shape.name for shape in shapes} != SHAPE_NAMES:
		raise RuntimeError("horse model does not contain the expected shapes")

	model_nodes = named_nodes(model_data)
	for name, node in nodes.items():
		flat_node = model_nodes.get(name)
		if flat_node is None:
			continue
		difference = maximum_matrix_difference(
			node.get_transform(root), flat_node.get_transform(model_root))
		if difference > 0.001:
			raise RuntimeError(
				f"hierarchical bind transform differs for {name!r}: {difference}")

	for shape in shapes:
		skin = shape.skin_instance
		if skin is None:
			raise RuntimeError(f"{shape.name!r} has no skin instance")
		skin.skeleton_root = root
		for index in range(len(skin.bones)):
			bone = skin.bones[index]
			if bone is None or bone.name not in nodes:
				raise RuntimeError(f"{shape.name!r} has an unmapped skin bone")
			skin.bones[index] = nodes[bone.name]
	append_children(root, shapes)
	return shapes


def add_controller(skeleton_data, animation_data, root, nodes):
	if len(animation_data.roots) != 1 or not isinstance(
		animation_data.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("animation is not an NiControllerSequence KF")
	sequence = animation_data.roots[0]
	names = animated_names(sequence)
	missing = [name for name in names if name not in nodes]
	if missing:
		raise RuntimeError("animation nodes missing from skeleton: " + ", ".join(
			name.decode("ascii", errors="replace") for name in missing))

	controller = NifFormat.NiMultiTargetTransformController()
	controller.flags = 108
	controller.frequency = 1.0
	controller.phase = 0.0
	controller.start_time = FLOAT_MAX
	controller.stop_time = -FLOAT_MAX
	controller.target = root
	controller.num_extra_targets = len(names)
	controller.extra_targets.update_size()
	for index, name in enumerate(names):
		controller.extra_targets[index] = nodes[name]

	manager = NifFormat.NiControllerManager()
	manager.next_controller = controller
	manager.flags = 76
	manager.frequency = 1.0
	manager.phase = 0.0
	manager.start_time = FLOAT_MAX
	manager.stop_time = -FLOAT_MAX
	manager.target = root

	palette_objects = list(nodes.values())
	palette = NifFormat.NiDefaultAVObjectPalette()
	palette.num_objs = len(palette_objects)
	palette.objs.update_size()
	for entry, obj in zip(palette.objs, palette_objects):
		entry.name = obj.name
		entry.av_object = obj
	manager.object_palette = palette

	sequence.name = b"Forward"
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	sequence.manager = manager
	sequence.target_name = root.name
	for block in sequence.controlled_blocks:
		block.controller = controller
	manager.num_controller_sequences = 1
	manager.controller_sequences.update_size()
	manager.controller_sequences[0] = sequence
	root.controller = manager
	return sequence


def set_animated_flag(root):
	flags = [extra for extra in root.extra_data_list
		if isinstance(extra, NifFormat.BSXFlags)]
	if len(flags) != 1:
		raise RuntimeError("skeleton must contain exactly one BSXFlags block")
	flags[0].integer_data = 3


def validate_output(path, expected_stop, expected_names):
	data = read_nif(path)
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.BSFadeNode):
		raise RuntimeError(f"{path.name} does not have a BSFadeNode root")
	root = data.roots[0]
	nodes = named_nodes(data)
	if b"CG" not in nodes or len(nodes[b"CG"].children) != 1:
		raise RuntimeError(f"{path.name} lost the hierarchical skeleton")
	shapes = [block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape) and block.name in SHAPE_NAMES]
	if {shape.name for shape in shapes} != SHAPE_NAMES:
		raise RuntimeError(f"{path.name} lost horse geometry")
	for shape in shapes:
		skin = shape.skin_instance
		if skin is None or skin.skeleton_root is not root:
			raise RuntimeError(f"{shape.name!r} has the wrong skeleton root")
		for index in range(len(skin.bones)):
			bone = skin.bones[index]
			if bone is None or nodes.get(bone.name) is not bone:
				raise RuntimeError(f"{shape.name!r} has an external skin bone")
	bsx = next((extra for extra in root.extra_data_list
		if isinstance(extra, NifFormat.BSXFlags)), None)
	if bsx is None or bsx.integer_data != 3:
		raise RuntimeError(f"{path.name} has the wrong animated-object BSX flags")
	manager = root.controller
	if not isinstance(manager, NifFormat.NiControllerManager):
		raise RuntimeError(f"{path.name} has no controller manager")
	controller = manager.next_controller
	if not isinstance(controller, NifFormat.NiMultiTargetTransformController):
		raise RuntimeError(f"{path.name} has no multi-target controller")
	if len(manager.controller_sequences) != 1:
		raise RuntimeError(f"{path.name} does not contain one sequence")
	sequence = manager.controller_sequences[0]
	if sequence.name != b"Forward" or sequence.manager is not manager:
		raise RuntimeError(f"{path.name} has an invalid Forward sequence")
	if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		raise RuntimeError(f"{path.name} is not looping")
	if not math.isclose(sequence.stop_time, expected_stop, abs_tol=1e-5):
		raise RuntimeError(f"{path.name} has the wrong duration")
	actual_names = animated_names(sequence)
	if actual_names != expected_names:
		raise RuntimeError(f"{path.name} controlled-node order changed")
	if tuple(target.name for target in controller.extra_targets) != expected_names:
		raise RuntimeError(f"{path.name} controller targets changed")
	for block in sequence.controlled_blocks:
		if block.controller is not controller or block.interpolator is None:
			raise RuntimeError(f"{path.name} has an incomplete controller link")
	return {
		"file": path.name,
		"duration_seconds": sequence.stop_time - sequence.start_time,
		"controlled_nodes": len(sequence.controlled_blocks),
		"shapes": len(shapes),
		"bsx_flags": bsx.integer_data,
	}


def build_one(source_root, animation_name, output_name):
	skeleton_data = read_nif(source_root / "skeleton.nif")
	model_data = read_nif(source_root / "horse.nif")
	animation_data = read_nif(source_root / animation_name)
	if len(skeleton_data.roots) != 1 or not isinstance(
		skeleton_data.roots[0], NifFormat.BSFadeNode):
		raise RuntimeError("unexpected HAP skeleton root")
	root = skeleton_data.roots[0]
	nodes = named_nodes(skeleton_data)
	remap_shapes(model_data, skeleton_data, root, nodes)
	sequence = add_controller(skeleton_data, animation_data, root, nodes)
	set_animated_flag(root)
	destination = source_root / output_name
	output = BytesIO()
	skeleton_data.write(output)
	destination.write_bytes(output.getvalue())
	return validate_output(destination, sequence.stop_time, animated_names(sequence))


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source-root", type=Path, default=DEFAULT_SOURCE_ROOT)
	args = parser.parse_args()
	source_root = args.source_root.resolve()
	for filename in ("skeleton.nif", "horse.nif") + tuple(
		animation for animation, _ in ANIMATIONS):
		if not (source_root / filename).is_file():
			raise FileNotFoundError(source_root / filename)
	report = [build_one(source_root, animation, output)
		for animation, output in ANIMATIONS]
	report_path = source_root / "animation_test_report.json"
	report_path.write_text(json.dumps({"passed": True, "animations": report}, indent=2) + "\n",
		encoding="utf-8")
	for item in report:
		print(f"wrote {source_root / item['file']}: "
			f"{item['controlled_nodes']} nodes, {item['duration_seconds']:.3f}s loop")
	print(f"wrote {report_path}")


if __name__ == "__main__":
	main()
