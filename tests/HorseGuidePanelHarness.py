"""Exercise the production tips/horse panel renderer and release-based input."""
from pathlib import Path
import os
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/ConfigMenu.cpp').read_text()


def function(name):
    start = re.search(r'\bvoid\s+' + name + r'\s*\(', source).start()
    body = source.index('{', start)
    depth = 1
    end = body + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


assert re.search(r'Hints::ChoicePending\(\)\s*\|\|\s*HorseIntroduction::Pending\(\)', source)
assert 'HorseIntroduction::Open()' in source
assert 'if (s_notice) s_notice.ended(NoticeEnd::Interrupted);' in function('Close')
assert 'Thunderdome::WelcomePending()' in source
with tempfile.TemporaryDirectory(prefix='horse-guide-panel-') as directory:
    tmp = Path(directory)
    (tmp / 'Notice.inc').write_text(source[source.index('enum class NoticeEnd'):source.index('Notice s_notice;')] + 'Notice s_notice;\n')
    (tmp / 'Choice.inc').write_text('\n'.join(function(name) for name in
                                            ('DrawChoice', 'FeatureNotice', 'OpenNotice', 'CloseChoice', 'UpdateChoiceInput')))
    for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g',
                       '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        binary = tmp / mode
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, '-I', str(tmp),
                        str(ROOT / 'tests/HorseGuidePanelHarness.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
        print(f'PASS production guide panel: {mode}')
