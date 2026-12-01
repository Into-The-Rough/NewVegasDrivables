import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import render_hap_riding_polish as renderer


def main():
	values = sys.argv[sys.argv.index("--") + 1:]
	index = values.index("--rider-phase-offset")
	offset = float(values[index + 1])
	del values[index:index + 2]
	rider = Path(values[values.index("--rider-kf") + 1])
	output = Path(values[values.index("--output-directory") + 1])
	original = renderer.composite.sample_basis
	samples = 0

	def shifted(armature, action, frame):
		nonlocal samples
		if action.name == rider.stem:
			first, last = renderer.composite.frame_range(action)
			frame = min(last, max(first, frame + offset * 30))
			samples += 1
		return original(armature, action, frame)

	renderer.composite.sample_basis = shifted
	sys.argv = [sys.argv[0], "--", *values]
	renderer.main()
	if samples < 2:
		raise RuntimeError(f"phase test did not bind {rider.stem}: {samples}")
	path = output / "contact-report.json"
	report = json.loads(path.read_text())
	report["rider_phase_offset_seconds"] = offset
	report["phase_offset_samples"] = samples
	path.write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
	main()
