import argparse
import json
from pathlib import Path


#unity (x right, y up, z forward, LH) -> blender (x right, y forward, z up, RH),
#one reflection through the y=z plane, no left-right mirror. conjugating every
#world matrix by it converts poses without touching handed rotation semantics
def convert(m):
	#rows of C @ M @ C for C = swap(y,z)
	return [
		[m[0][0], m[0][2], m[0][1], m[0][3]],
		[m[2][0], m[2][2], m[2][1], m[2][3]],
		[m[1][0], m[1][2], m[1][1], m[1][3]],
		[0.0, 0.0, 0.0, 1.0],
	]


def matmul(a, b):
	return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def local_matrix(values):
	px, py, pz, qx, qy, qz, qw = values
	xx, yy, zz = qx * qx, qy * qy, qz * qz
	xy, xz, yz = qx * qy, qx * qz, qy * qz
	wx, wy, wz = qw * qx, qw * qy, qw * qz
	return [
		[1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy), px],
		[2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx), py],
		[2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy), pz],
		[0.0, 0.0, 0.0, 1.0],
	]


def compose_world(tracks, frame):
	world = {}
	for path in tracks:
		parent = path.rsplit("/", 1)[0] if "/" in path else None
		local = local_matrix(tracks[path][frame] if frame is not None else tracks[path])
		world[path] = matmul(world[parent], local) if parent in world else local
	return world


def skeleton_only(world):
	skip = ("Armature", "Geometry", "Armature_Mesh", "Skeleton")
	return {p.split("/")[-1]: convert(m) for p, m in world.items()
		if p.split("/")[-1] not in skip}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--baked", required=True)
	parser.add_argument("--out", required=True)
	parser.add_argument("--clip", default="")
	args = parser.parse_args()
	baked = Path(args.baked)
	out_root = Path(args.out)
	out_root.mkdir(parents=True, exist_ok=True)
	rest = json.load(open(baked / "_rest.json"))
	rest_world = skeleton_only(compose_world(rest["bones"], None))
	clips = sorted(p for p in baked.glob("*.json") if p.name != "_rest.json")
	if args.clip:
		clips = [p for p in clips if p.stem == args.clip]
	for clip_path in clips:
		clip = json.load(open(clip_path))
		frames = [skeleton_only(compose_world(clip["bones"], f))
			for f in range(clip["frames"])]
		out = out_root / f"{clip['clip']}.json"
		out.write_text(json.dumps({
			"action": clip["clip"],
			"fps": clip["fps"],
			"rest": rest_world,
			"frames": frames,
		}), encoding="utf-8")
		print(f"clip {clip['clip']}: {len(frames)} frames -> {out.name}")


if __name__ == "__main__":
	main()
