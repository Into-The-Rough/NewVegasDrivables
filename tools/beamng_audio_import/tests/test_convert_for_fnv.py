import sys
import tempfile
import unittest
import wave
from pathlib import Path

import numpy as np


sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from convert_for_fnv import loop_crossfade, render_profile, source_roles, write_pcm16


class ConvertForFnvTests(unittest.TestCase):
    def test_loop_crossfade_closes_boundary(self):
        samples = np.linspace(-1.0, 1.0, 1000)
        converted, used = loop_crossfade(samples, 100)
        self.assertEqual(used, 100)
        self.assertEqual(len(converted), 900)
        self.assertLess(abs(converted[0] - converted[-1]), 0.01)
        self.assertGreater(abs(samples[0] - samples[-1]), 1.9)

    def test_silent_placeholder_is_not_shortened(self):
        samples = np.zeros(1000)
        converted, used = loop_crossfade(samples, 100)
        self.assertEqual(used, 0)
        self.assertEqual(len(converted), len(samples))
        np.testing.assert_array_equal(converted, samples)

    def test_source_roles_and_profile_rewrite(self):
        loop_hash = "a" * 64
        one_shot_hash = "b" * 64
        provenance = {
            "outputs": [
                {"output": f"samples/{loop_hash}.wav", "uses": [{"rpm": 1000}]},
                {"output": f"samples/{one_shot_hash}.ogg", "uses": [{"state": "start"}]},
            ]
        }
        tasks = source_roles(provenance)
        self.assertEqual([(record["output"], role) for record, role in tasks], [
            (f"samples/{loop_hash}.wav", "loop"),
            (f"samples/{one_shot_hash}.ogg", "oneshot"),
        ])
        source = (
            "sFormatStatus=working-masters-not-runtime-ready\n"
            "bRequiresMonoDerivative=1\n"
            f"engine.on.0=1000|samples/{loop_hash}.wav|1\n"
            f"sSample.start=samples/{one_shot_hash}.ogg\n"
        )
        converted = render_profile(source, {(loop_hash, "loop"), (one_shot_hash, "oneshot")})
        self.assertIn(f"engine.on.0=1000|runtime/{loop_hash}.loop.wav|1", converted)
        self.assertIn(f"sSample.start=runtime/{one_shot_hash}.oneshot.wav", converted)
        self.assertIn("sFormatStatus=fnv-converted-not-deployed", converted)
        self.assertIn("bRequiresMonoDerivative=0", converted)

    def test_pcm_output_contract(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "test.wav"
            write_pcm16(path, np.array([-0.5, 0.0, 0.5]), 44100)
            with wave.open(str(path), "rb") as stream:
                self.assertEqual(stream.getnchannels(), 1)
                self.assertEqual(stream.getsampwidth(), 2)
                self.assertEqual(stream.getframerate(), 44100)
                self.assertEqual(stream.getnframes(), 3)


if __name__ == "__main__":
    unittest.main()
