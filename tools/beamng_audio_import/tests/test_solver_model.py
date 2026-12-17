"""The solver must model the runtime, not a plausible approximation of it.

Every case here is a mismatch that shipped at least once: dropped string settings, a sweep in
the wrong RPM domain, layers clamped independently, and a bake applied twice.
"""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import check_levels as levels
from profile_model import parse_profiles

P = "Data\\Sound\\fx\\drivables\\profiles"


def build(extra="", nodes=("800", "2000")):
    text = ("[AudioProfile.sample]\n"
            "sVehicleProfile=Vehicle1\n"
            f"{extra}"
            f"engine.on.count={len(nodes)}\n")
    for index, rpm in enumerate(nodes):
        text += f"engine.on.{index}={rpm}|{P}\\n{index}.wav|1\n"
    handle = tempfile.NamedTemporaryFile("w", suffix=".ini", delete=False, encoding="utf-8")
    handle.write(text)
    handle.close()
    return parse_profiles(handle.name, runtime=True)[0]


class SolverModelTests(unittest.TestCase):
    def test_string_settings_survive_parsing(self):
        profile = build("sNodeBlend=switch\nsCrossfadeCurve=equal-power\n"
                        "sLoadCrossfadeCurve=linear\nsMissingOffLoadFallback=omit\n")
        self.assertEqual(profile.settings.get("sNodeBlend"), "switch")
        self.assertEqual(profile.settings.get("sCrossfadeCurve"), "equal-power")
        self.assertEqual(profile.settings.get("sLoadCrossfadeCurve"), "linear")
        self.assertEqual(profile.settings.get("sMissingOffLoadFallback"), "omit")

    def test_switch_mode_plays_one_node_and_crossfade_plays_two(self):
        switch = build("sNodeBlend=switch\n")
        blend = build("sNodeBlend=crossfade\n")
        self.assertEqual(len(levels.bank_voices(switch, "engine.on", 1400.0)), 1)
        self.assertEqual(len(levels.bank_voices(blend, "engine.on", 1400.0)), 2)

    def test_sweep_runs_in_physical_rpm_for_a_mapped_profile(self):
        profile = build("fSourceIdleRPM=400\nfSourceRedlineRPM=2000\n"
                        "fPhysicalIdleRPM=800\nfPhysicalRedlineRPM=6300\n",
                        nodes=("400", "2000"))
        points = levels.sweep_points(profile)
        self.assertAlmostEqual(min(points), 800.0, delta=1.0)
        self.assertAlmostEqual(max(points), 6300.0, delta=1.0)
        #a physical sweep point must map back to the donor node it came from
        self.assertAlmostEqual(levels.map_source_rpm(profile, 6300.0), 2000.0, delta=1.0)

    def test_pitch_rise_keeps_source_recording(self):
        profile = build("sNodeBlend=switch\nfPitchRise=.25\nfPitchRiseStartRPM=3300\nfPitchRiseEndRPM=7900\n",
                        nodes=("3300", "5600", "7900"))
        for index, (rpm, speed) in enumerate([(3300, 1), (5600, 1.125), (7900, 1.25)]):
            [(path, _, pitch)] = levels.bank_voices(profile, "engine.on", rpm)
            self.assertEqual(path, profile.banks["engine.on"][index].path)
            self.assertAlmostEqual(pitch, speed)

    def test_midrange_lift_round_trip(self):
        profile = build("fSourceIdleRPM=2300\nfSourceRedlineRPM=11000\n"
                        "fPhysicalIdleRPM=1300\nfPhysicalRedlineRPM=10500\nfMidrangeLift=0.20\n")
        for physical, source in [(1300, 2300), (3140, 4040), (6820, 9260), (10500, 11000)]:
            self.assertAlmostEqual(levels.map_source_rpm(profile, physical), source)
        for rpm in range(1300, 10501, 25):
            self.assertAlmostEqual(levels.inverse_map_rpm(profile, levels.map_source_rpm(profile, rpm)), rpm, places=4)

    def test_layers_clamp_independently(self):
        #engine far below unity, exhaust already at it, so one trim cannot move both the same way
        profile = build("fEngineMainGainDb=-27\nfExhaustMainGainDb=-1\nsNodeBlend=switch\n")
        profile.banks["exhaust.on"] = profile.banks["engine.on"]
        quiet = levels.runtime_voices(profile, 1400.0, 1.0, 0.0, True)
        loud = levels.runtime_voices(profile, 1400.0, 1.0, 20.0, True)
        self.assertGreater(sum(gain for _, gain in loud), sum(gain for _, gain in quiet))
        #both layers clamp at unity, so a further 20 dB changes nothing
        capped = levels.runtime_voices(profile, 1400.0, 1.0, 40.0, True)
        self.assertAlmostEqual(sum(gain for _, gain in loud), sum(gain for _, gain in capped), places=6)

    def test_duplicate_merging_uses_the_mixers_tolerance(self):
        profile = build("sNodeBlend=switch\n")
        profile.banks["engine.off"] = profile.banks["engine.on"]
        voices = levels.runtime_voices(profile, 1400.0, 0.5, 0.0, False)
        paths = [path for path, _ in voices]
        self.assertEqual(len(paths), len(set(paths)), "identical node and speed must merge to one voice")

    def test_exhaust_selection_comes_from_the_vehicle_config(self):
        with tempfile.TemporaryDirectory() as directory:
            config = Path(directory) / "NewVegasDrivables.ini"
            config.write_text("[Vehicle1]\nsAudioProfile=one\nbProfileExhaust=1\n"
                              "[Vehicle2]\nsAudioProfile=two\n", encoding="utf-8")
            self.assertEqual(levels.exhaust_set(config), {"one"})


if __name__ == "__main__":
    unittest.main()
