import sys
import tempfile
import unittest
from pathlib import Path


sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from profile_model import (
    MixerState,
    ProfileError,
    RpmNode,
    load_bank_blend,
    parse_profiles,
    pitch_ratio,
    profiles_by_form,
    select_nodes,
    shift_attenuation,
)


class ProfileModelTests(unittest.TestCase):
    def setUp(self):
        self.nodes = [RpmNode(800, "samples/a.wav"), RpmNode(2000, "samples/b.wav"), RpmNode(4000, "samples/c.wav")]

    def test_rpm_node_selection_and_boundaries(self):
        lower, upper, blend = select_nodes(self.nodes, 1400)
        self.assertEqual((lower.rpm, upper.rpm), (800, 2000))
        self.assertAlmostEqual(blend, 0.5)
        self.assertEqual(select_nodes(self.nodes, 100)[0:2], (self.nodes[0], self.nodes[0]))
        self.assertEqual(select_nodes(self.nodes, 9000)[0:2], (self.nodes[-1], self.nodes[-1]))

    def test_pitch_ratio(self):
        self.assertAlmostEqual(pitch_ratio(3000, 2000), 1.5)
        self.assertAlmostEqual(pitch_ratio(100, 1000, 0.75, 1.25), 0.75)
        self.assertAlmostEqual(pitch_ratio(3000, 1000, 0.75, 1.25), 1.25)

    def test_load_bank_blending_and_fallbacks(self):
        self.assertEqual(load_bank_blend(0.25, True, True), (0.75, 0.25))
        self.assertEqual(load_bank_blend(0.25, False, True), (0.0, 1.0))
        self.assertEqual(load_bank_blend(0.25, True, False), (1.0, 0.0))
        self.assertEqual(load_bank_blend(0.25, False, False), (0.0, 0.0))

    def test_shift_envelope_timing(self):
        self.assertEqual(shift_attenuation(-0.1, 1.0), 1.0)
        self.assertEqual(shift_attenuation(1.0, 1.0), 1.0)
        self.assertAlmostEqual(shift_attenuation(0.075, 1.0), 0.775)
        self.assertEqual(shift_attenuation(0.3, 1.0), 0.55)
        self.assertAlmostEqual(shift_attenuation(0.775, 1.0), 0.775)

    def test_runtime_shift_settings_use_shared_rejection_codes(self):
        cases = (
            ("fShiftAttackFraction=0\n", "shift-envelope-invalid"),
            ("fShiftRpmGlideStartFraction=0.4\nfShiftRpmGlideEndFraction=0.5\n",
             "shift-glide-invalid"),
            ("fShiftNodeFadeScale=0.9\n", "shift-fade-scale-invalid"),
        )
        for settings, expected in cases:
            with self.subTest(expected=expected), tempfile.TemporaryDirectory() as directory:
                path = Path(directory) / "audio.ini"
                path.write_text(
                    "[AudioProfile.test]\n"
                    + settings
                    + "engine.on.count=1\n"
                    "engine.on.0=1000|Data\\Sound\\fx\\a.wav|1\n",
                    encoding="utf-8",
                )
                with self.assertRaises(ProfileError) as raised:
                    parse_profiles(path, runtime=True)
                self.assertEqual(raised.exception.code, expected)

    def test_profile_parsing_assignment_and_auxiliary_fallback(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "samples").mkdir()
            for name in ("a.wav", "b.wav", "start.ogg", "shift_a.wav", "shift_b.wav"):
                (root / "samples" / name).write_bytes(b"test")
            profile_path = root / "audio.ini"
            profile_path.write_text(
                "[AudioProfile.test]\n"
                "sForm=New Vegas Drivables.esm|000ADB\n"
                "sSample.start=samples/start.ogg\n"
                "upshift.count=2\n"
                "upshift.0=samples/shift_a.wav|0.8|2\n"
                "upshift.1=samples/shift_b.wav|0.7|1\n"
                "engine.off.count=0\n"
                "engine.on.count=2\n"
                "engine.on.0=800|samples/a.wav|1\n"
                "engine.on.1=2000|samples/b.wav|0.8\n",
                encoding="utf-8",
            )
            profiles = parse_profiles(profile_path, require_files=True)
            by_form = profiles_by_form(profiles)
            profile = by_form["new vegas drivables.esm|000adb"]
            self.assertEqual(profile.optional_sample("start"), "samples/start.ogg")
            self.assertIsNone(profile.optional_sample("transmission"))
            self.assertEqual(len(profile.one_shots["upshift"]), 2)
            self.assertEqual(profile.one_shots["upshift"][0].weight, 2.0)
            self.assertNotIn("engine.off", profile.banks)

    def test_duplicate_rpm_rejected(self):
        self._assert_bad_nodes(1000, 1000, "duplicate")

    def test_unsorted_rpm_rejected(self):
        self._assert_bad_nodes(2000, 1000, "unsorted")

    def _assert_bad_nodes(self, first, second, word):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "audio.ini"
            path.write_text(
                "[AudioProfile.test]\n"
                "sForm=x.esp|000001\n"
                "engine.on.count=2\n"
                f"engine.on.0={first}|samples/a.wav\n"
                f"engine.on.1={second}|samples/b.wav\n",
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ValueError, word):
                parse_profiles(path)

    def test_invalid_and_missing_files(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "audio.ini"
            path.write_text(
                "[AudioProfile.test]\n"
                "sForm=x.esp|000001\n"
                "engine.on.count=1\n"
                "engine.on.0=1000|samples/missing.wav\n",
                encoding="utf-8",
            )
            with self.assertRaises(FileNotFoundError):
                parse_profiles(path, require_files=True)
            path.write_text(
                "[AudioProfile.test]\n"
                "sForm=x.esp|000001\n"
                "engine.on.count=1\n"
                "engine.on.0=1000|../outside.wav\n",
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ValueError, "contained"):
                parse_profiles(path)

    def test_duplicate_vehicle_assignment_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "audio.ini"
            path.write_text(
                "[AudioProfile.one]\n"
                "sForm=x.esp|000001\n"
                "engine.on.count=1\n"
                "engine.on.0=1000|samples/a.wav\n"
                "[AudioProfile.two]\n"
                "sForm=X.ESP|000001\n"
                "engine.on.count=1\n"
                "engine.on.0=1000|samples/b.wav\n",
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ValueError, "duplicate vehicle"):
                parse_profiles(path)

    def test_state_teardown(self):
        stopped = []
        state = MixerState(["engine_a", "engine_b"], ["shift"], 0.2, 0.5)
        state.teardown(stopped.append)
        self.assertEqual(stopped, ["engine_a", "engine_b", "shift"])
        self.assertEqual(state.voices, [])
        self.assertEqual(state.one_shots, [])
        self.assertEqual((state.shift_elapsed, state.shift_duration), (0.0, 0.0))


if __name__ == "__main__":
    unittest.main()
