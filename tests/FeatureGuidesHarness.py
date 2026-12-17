"""Run the shipped card selection and copy with simulated game state."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/FeatureGuides.cpp').read_text()
with tempfile.TemporaryDirectory() as directory:
    tmp = Path(directory)
    (tmp / 'Guides.inc').write_text(source[source.index('namespace Drivables::FeatureGuides'):])
    for rail in (0, 1):
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1',
                        '-fsanitize=address,undefined', '-no-pie', f'-DDRIVABLES_RAIL={rail}',
                        '-isystem', str(root), '-I', str(tmp), str(root / 'tests/FeatureGuidesHarness.cpp'),
                        '-o', str(tmp / 'check')], check=True)
        subprocess.run([str(tmp / 'check')], check=True)
