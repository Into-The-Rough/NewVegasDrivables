import sys
import tempfile
import unittest
import wave
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from deploy_runtime import (DeployError, calibrated_bank_gains, calibrated_idle,
                            calibrated_lifecycle_gain,
                            calibrated_lifecycle_peak_limit, calibrated_node_gains,
                            calibrated_node_peak_limits, drivetrain_rpm_ranges,
                            preserved_sections, render_derivative, render_startup_derivative)
from profile_model import AudioProfile, RpmNode


class DeployRuntimeTests(unittest.TestCase):
    def test_vehicle_engine_ranges_are_read_from_the_drivetrain(self):
        with tempfile.TemporaryDirectory() as directory:
            config = Path(directory) / "NewVegasDrivables.ini"
            config.write_text(
                "[Vehicle1]\nfEngineIdleRPM=900\nfEngineRedlineRPM=6500\n"
                "[Vehicle2]\nfEngineIdleRPM=650\nfEngineRedlineRPM=3200\n",
                encoding="utf-8",
            )
            self.assertEqual(
                drivetrain_rpm_ranges(config),
                {"Vehicle1": (900.0, 6500.0), "Vehicle2": (650.0, 3200.0)},
            )

    def test_invalid_vehicle_engine_range_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            config = Path(directory) / "NewVegasDrivables.ini"
            config.write_text(
                "[Vehicle1]\nfEngineIdleRPM=900\nfEngineRedlineRPM=800\n",
                encoding="utf-8",
            )
            with self.assertRaises(DeployError):
                drivetrain_rpm_ranges(config)

    def test_node_calibration_requires_a_runtime_node(self):
        profile = AudioProfile("motorcycle", "test.esp|1")
        profile.banks["engine.on"] = [RpmNode(902, "idle.wav", 1.0)]
        gains = calibrated_node_gains(
            profile, {"node_gain_db": {"engine.on": {"902": -1.5}}})
        self.assertEqual(gains[("engine.on", 902.0)], -1.5)
        with self.assertRaises(DeployError):
            calibrated_node_gains(
                profile, {"node_gain_db": {"engine.on": {"1126": 12.5}}})

    def test_node_peak_limit_requires_a_runtime_node_and_headroom(self):
        profile = AudioProfile("hotrod", "test.esp|1")
        profile.banks["engine.off"] = [RpmNode(850, "idle.wav", 1.0)]
        limits = calibrated_node_peak_limits(
            profile, {"node_peak_limit_dbfs": {"engine.off": {"850": -6}}})
        self.assertEqual(limits[("engine.off", 850.0)], -6.0)
        with self.assertRaises(DeployError):
            calibrated_node_peak_limits(
                profile, {"node_peak_limit_dbfs": {"engine.off": {"900": -6}}})
        with self.assertRaises(DeployError):
            calibrated_node_peak_limits(
                profile, {"node_peak_limit_dbfs": {"engine.off": {"850": 0}}})

    def test_idle_and_lifecycle_calibrations_are_bounded(self):
        profile = AudioProfile("highwayman", "test.esp|1")
        idle = calibrated_idle(
            profile, {"idle": {"boost_db": 17.1, "end_rpm": 1400}}, 700)
        self.assertEqual(idle, {"boost_db": 17.1, "start_rpm": 700.0, "end_rpm": 1400.0})
        self.assertEqual(calibrated_lifecycle_gain(
            profile, {"shutdown": {"gain_db": 24}}, "shutdown"), 24.0)
        self.assertEqual(calibrated_lifecycle_peak_limit(
            profile, {"shutdown": {"peak_limit_dbfs": -6}}, "shutdown"), -6.0)
        with self.assertRaises(DeployError):
            calibrated_idle(profile, {"idle": {"boost_db": 31, "end_rpm": 1400}}, 700)
        with self.assertRaises(DeployError):
            calibrated_lifecycle_gain(profile, {"shutdown": {"gain_db": 31}}, "shutdown")
        with self.assertRaises(DeployError):
            calibrated_lifecycle_peak_limit(
                profile, {"shutdown": {"peak_limit_dbfs": 0}}, "shutdown")

    def test_bank_gain_calibration_requires_a_runtime_bank_and_unity_bound(self):
        profile = AudioProfile("highwayman", "test.esp|1")
        profile.banks["engine.off"] = [RpmNode(850, "idle.wav", 1.0)]
        gains = calibrated_bank_gains(
            profile, {"bank_gain": {"engine.off": 0.8}})
        self.assertEqual(gains, {"fEngineOffLoadGain": 0.8})
        with self.assertRaises(DeployError):
            calibrated_bank_gains(profile, {"bank_gain": {"exhaust.off": 0.8}})
        with self.assertRaises(DeployError):
            calibrated_bank_gains(profile, {"bank_gain": {"engine.off": 1.1}})

    def test_preserved_profiles_are_available_to_binding_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "preserved.ini"
            path.write_text(
                "[AudioProfile.vertibird]\n"
                "engine.off.0=1300|Data\\Sound\\fx\\rotor.wav|1\n",
                encoding="utf-8",
            )
            blocks, paths = preserved_sections(path)
            self.assertIn("vertibird", blocks)
            self.assertEqual(paths, {"Data\\Sound\\fx\\rotor.wav"})

    def test_startup_render_is_trimmed_blended_and_faded(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            start = root / "start.wav"
            idle = root / "idle.wav"

            def write(path, samples):
                with wave.open(str(path), "wb") as stream:
                    stream.setparams((1, 2, 1000, len(samples), "NONE", "not compressed"))
                    stream.writeframes(np.asarray(samples, dtype="<i2").tobytes())

            write(start, np.full(2000, 16000))
            write(idle, np.full(2000, 2000))
            payload, _, seconds = render_startup_derivative(
                start, idle, 6.0, 0.0, 1.15, 1.05, peak_limit_dbfs=-6.0)
            rendered = root / "rendered.wav"
            rendered.write_bytes(payload)
            with wave.open(str(rendered), "rb") as stream:
                samples = np.frombuffer(stream.readframes(stream.getnframes()), dtype="<i2")
            self.assertAlmostEqual(seconds, 1.15, places=3)
            self.assertEqual(len(samples), 1150)
            self.assertGreater(abs(int(samples[0])), 1900)
            ceiling = 32767.0 * 10.0 ** (-6.0 / 20.0)
            self.assertLessEqual(np.max(np.abs(samples.astype(np.int32))), ceiling)
            self.assertLessEqual(abs(int(samples[-1])), 1)

    def test_soft_limited_derivative_raises_body_without_crossing_ceiling(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "idle.wav"
            values = np.tile(np.array([-16000, -4000, 4000, 16000], dtype="<i2"), 250)
            with wave.open(str(source), "wb") as stream:
                stream.setparams((1, 2, 1000, len(values), "NONE", "not compressed"))
                stream.writeframes(values.tobytes())
            payload, _, _ = render_derivative(
                source, 12.0, 1.0, peak_limit_dbfs=-6.0)
            rendered = Path(directory) / "rendered.wav"
            rendered.write_bytes(payload)
            with wave.open(str(rendered), "rb") as stream:
                samples = np.frombuffer(stream.readframes(stream.getnframes()), dtype="<i2")
            ceiling = 32767.0 * 10.0 ** (-6.0 / 20.0)
            self.assertLessEqual(np.max(np.abs(samples.astype(np.int32))), ceiling)
            self.assertGreater(np.mean(np.abs(samples)), np.mean(np.abs(values)) * 1.4)


if __name__ == "__main__":
    unittest.main()
