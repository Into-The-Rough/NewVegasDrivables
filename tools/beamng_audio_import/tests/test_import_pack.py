import hashlib
import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path


sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from import_pack import Source, collect_plan, selected_variant, write_plan
from profile_model import parse_profiles


class ImportPackTests(unittest.TestCase):
    def test_shared_engine_bank_uses_the_requested_jbeam_layer(self):
        profile = {"sample_name": "BMW engine", "jbeam_variants": [
            {"jbeam": "bmw.jbeam", "layer": "exhaust", "parameters": {"mainGain": ["-30"]}},
            {"jbeam": "bmw.jbeam", "layer": "engine", "parameters": {"mainGain": ["-14"]}},
        ]}
        self.assertEqual(selected_variant(profile, "bmw.jbeam", "engine")["parameters"]["mainGain"], ["-14"])
        self.assertEqual(selected_variant(profile, "bmw.jbeam", "exhaust")["parameters"]["mainGain"], ["-30"])

    def fixture(self, root, missing=False, unsorted=False):
        archive_path = root / "pack with spaces.zip"
        payload = b"synthetic audio bytes"
        with zipfile.ZipFile(archive_path, "w") as archive:
            archive.writestr("art/sound/engine/test/a.wav", payload)
            if not missing:
                archive.writestr("art/sound/engine/test/b.wav", payload)
        digest = hashlib.sha256(payload).hexdigest()
        paths = ["art/sound/engine/test/a.wav", "art/sound/engine/test/b.wav"]
        records = []
        for path in paths:
            records.append(
                {
                    "relative_source_path": path,
                    "absolute_source_path": f"{archive_path}!/{path}",
                    "sha256": digest,
                    "codec": "pcm_s16le",
                    "sample_rate_hz": 44100,
                    "bit_depth": 16,
                    "channel_count": 2,
                    "duration_seconds": "1.0",
                    "file_size_bytes": len(payload),
                    "referencing_configuration_file": "art/sound/blends/test.sfxBlend2D.json",
                }
            )
        first_rpm, second_rpm = (2000, 1000) if unsorted else (1000, 2000)
        variant = {
            "jbeam": "vehicles/test/engine.jbeam",
            "parameters": {
                "mainGain": ["-5"],
                "onLoadGain": ["1"],
                "offLoadGain": ["0.8"],
                "minLoadMix": ["0"],
                "maxLoadMix": ["1"],
            },
        }
        profile = {
            "sample_name": "test engine",
            "banks": [
                {"state": "off-load", "nodes": [{"path": paths[0], "rpm": 1000}]},
                {
                    "state": "on-load",
                    "nodes": [
                        {"path": paths[0], "rpm": first_rpm},
                        {"path": paths[1], "rpm": second_rpm},
                    ],
                },
            ],
            "jbeam_variants": [variant],
        }
        engine_sets = {"engine_sets": [{"id": "test_set", "blend_profiles": [profile]}]}
        assignments = {
            "assignments": [
                {
                    "vehicle_name": "Test Car",
                    "form": "test.esp|000001",
                    "engine_set_id": "test_set",
                    "engine_profile": "test engine",
                    "reference_jbeam": "vehicles/test/engine.jbeam",
                }
            ]
        }
        return archive_path, {"records": records}, engine_sets, assignments

    def test_deduplicated_import_and_generated_profile(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            archive_path, manifest, sets, assignments = self.fixture(root)
            source = Source(archive_path)
            try:
                profiles, assets = collect_plan(source, manifest, sets, assignments, set())
                self.assertEqual(len(assets), 1)
                output = root / "selected output"
                write_plan(source, output, profiles, assets, False)
            finally:
                source.close()
            self.assertEqual(len(list((output / "samples").iterdir())), 1)
            parsed = parse_profiles(output / "NewVegasDrivablesAudio.ini", require_files=True)
            self.assertEqual(parsed[0].form, "test.esp|000001")
            provenance = json.loads((output / "provenance_manifest.json").read_text())
            self.assertEqual(len(provenance["outputs"]), 1)
            self.assertEqual(len(provenance["outputs"][0]["source_candidates"]), 2)

    def test_missing_source_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            archive_path, manifest, sets, assignments = self.fixture(root, missing=True)
            source = Source(archive_path)
            try:
                with self.assertRaises(FileNotFoundError):
                    collect_plan(source, manifest, sets, assignments, set())
            finally:
                source.close()

    def test_unsorted_source_mapping_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            archive_path, manifest, sets, assignments = self.fixture(root, unsorted=True)
            source = Source(archive_path)
            try:
                with self.assertRaisesRegex(ValueError, "unsorted"):
                    collect_plan(source, manifest, sets, assignments, set())
            finally:
                source.close()


if __name__ == "__main__":
    unittest.main()
