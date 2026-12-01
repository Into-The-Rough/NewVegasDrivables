"""A journey lane sweep never keeps a far half that did not complete, and a cast that fails records the query stage it stopped at."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
nav = re.sub(r'\s+', '', (ROOT / 'drivables/JourneyNavigation.cpp').read_text(encoding='utf-8'))
assert 'boolkeepDistant=distant.complete&&!terrainAttempt' in nav, 'an incomplete far half is swept again, never kept'
assert 'sweep.failed=!complete||!result.valid;sweep.stage=unsigned(result.stage);' in nav, 'a failed cast keeps the stage it stopped at'
print('clearance sweep: incomplete far halves swept again, failed casts keep their stage')
