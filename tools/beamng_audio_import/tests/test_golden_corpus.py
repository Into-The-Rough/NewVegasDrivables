import sys
import unittest
from pathlib import Path


sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from profile_model import ProfileError, parse_profiles


GOLDEN = Path(__file__).resolve().parent / "golden"


def expectation(path):
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.startswith("; expect:"):
            return line.split(":", 1)[1].strip()
    return None


class GoldenCorpusTests(unittest.TestCase):
    """The same corpus is executed by tests/VehicleAudioHarness.cpp, so both parsers must agree.

    Each file carries exactly one defect. The C++ parser rejects a single profile and keeps
    reading, this parser aborts the file, so a shared file must never contain two defects.
    """

    def test_corpus_present(self):
        self.assertTrue(GOLDEN.is_dir())
        files = sorted(GOLDEN.glob("*.ini"))
        self.assertGreater(len(files), 10)
        for path in files:
            self.assertIsNotNone(expectation(path), f"{path.name} has no expect marker")

    def test_accepted_files_parse(self):
        for path in sorted(GOLDEN.glob("accept_*.ini")):
            with self.subTest(path.name):
                self.assertEqual(expectation(path), "accept")
                profiles = parse_profiles(path, runtime=True)
                self.assertEqual(len(profiles), 1)
                self.assertTrue(profiles[0].banks.get("engine.on") or profiles[0].banks.get("engine.off"))

    def test_rejected_files_report_the_shared_code(self):
        for path in sorted(GOLDEN.glob("reject_*.ini")):
            with self.subTest(path.name):
                code = expectation(path)
                self.assertNotEqual(code, "accept")
                with self.assertRaises(ProfileError) as raised:
                    parse_profiles(path, runtime=True)
                self.assertEqual(raised.exception.code, code)


if __name__ == "__main__":
    unittest.main()
