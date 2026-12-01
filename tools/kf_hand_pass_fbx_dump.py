import json
import sys
from pathlib import Path


arguments = sys.argv[sys.argv.index("--") + 1:]
sys.path.insert(0, arguments[1])
import retarget_object_root_fbx_to_fnv as retarget


def rows(matrix):
	return [list(row) for row in matrix]


for source, output, rest_json in json.loads(Path(arguments[0]).read_text()):
	retarget._clear_scene()
	armature = retarget._import_fbx(Path(source))
	profile, _, _ = retarget._source_profile(armature)
	rest = retarget._canonical_rest(armature, profile, rest_json)
	_, _, _, frames = retarget._sample_animation(armature)
	Path(output).write_text(json.dumps({
		"rest": {name: rows(matrix) for name, matrix in rest.items()},
		"frames": [{name: rows(matrix) for name, matrix in sampled.items()} for sampled in frames],
	}))
	print(f"dumped {profile} {len(frames)} frames to {output}", flush=True)
