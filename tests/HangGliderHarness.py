"""Verify hang glider dynamics, thermal field, engine wiring, ESM records and INI profile."""
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def check_contains(rel, needles):
	text = (ROOT / rel).read_text(encoding="utf-8")
	for needle in needles:
		assert needle in text, f"{rel} missing expected hook: {needle}"


def main():
	with tempfile.TemporaryDirectory() as tmp:
		exe = Path(tmp) / "glider_harness"
		subprocess.run(
			["g++", "-std=c++17", "-Wall", "-Wextra", "-I", str(ROOT), str(ROOT / "tests/GliderDynamicsHarness.cpp"), "-o", str(exe)],
			check=True,
		)
		subprocess.run([str(exe)], check=True)

	check_contains("drivables/Config.h", ["GliderDynamics.h", "hangGlider", "IsHangGlider"])
	menu = (ROOT / "drivables/ConfigMenu.cpp").read_text()
	family = menu[menu.index("const char* VehicleFamily("):menu.index("SInt32 StableRowIndex(")]
	assert family.index('if (IsHangGlider(c)) return "HANG GLIDER";') < family.index("IsVtolAircraft(c)")
	check_contains("drivables/ConfigKeys.cpp", ['key == "bHangGlider"', "GliderDynamics::ApplyKey", "GliderDynamics::Valid"])
	check_contains("drivables/HangGlider.cpp", ["cmd.yawRate = -m.state.yawRate;"])
	check_contains("drivables/FlightShadow.cpp", ["HangGlider::Command"])
	check_contains("drivables/ChassisPresentation.cpp", ["HangGlider::Pose"])
	check_contains("drivables/ParkedVehicles.cpp", ["HangGlider::Coast"])
	check_contains("drivables/Overlays.h", ["gliderShown"])
	check_contains("drivables/Overlays.cpp", ["HangGlider::GaugeVisible", "HangGlider::DrawGauge"])
	check_contains("audio/FlightAudio.cpp", ["IsHangGlider(config)"])
	check_contains("Drivables.cpp", ["!s_mountPhase && IsVtolAircraft(s_cfg) && !IsHangGlider(s_cfg)", "HangGlider::Update(dt)", "HangGlider::Release()", "HangGlider::Reset()", "RideControls::SwallowActivate()", "snapshot.outcome.kind == VehicleBailout::kFreefall && s_cfg.hangGlider", "&& !IsHangGlider(*p)"])
	check_contains("drivables/RideControls.h", ["void SwallowActivate();"])
	check_contains("drivables/RideControls.cpp", ["s_swallowActivate", "void SwallowActivate()"])
	check_contains("main.cpp", ["HangGlider::Register(g_eventInterface)"])
	check_contains("config/NewVegasDrivables.ini", ["[Vehicle65]", "bHangGlider=1", "sForm=New Vegas Drivables.esm|000E70", "sLiveryIDs=000E72,000E73,000E74", "fTakeControlMassMax=0", "bDamageFx=0", "fCrashDetonateSpeed=0"])

	import sys
	sys.path.insert(0, str(ROOT / "tools"))
	from validate_motorcycle_rider_kf import load_nif
	kf = load_nif(str(ROOT / "mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvHangGliderPilot.kf")).roots[0]
	na = [b for b in kf.controlled_blocks if b.get_node_name() == b"Bip01 NonAccum"]
	assert len(na) == 1 and na[0].priority == 90, f"Bip01 NonAccum priority must be 90, got {[b.priority for b in na]}"
	assert abs(na[0].interpolator.translation.z - 74.2) < 0.05, f"unexpected Bip01 NonAccum z: {na[0].interpolator.translation.z}"

	print("HangGliderHarness: PASS")


if __name__ == "__main__":
	main()
