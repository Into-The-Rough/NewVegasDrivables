"""Every writer that adds force times dt to a hull runs only behind a world-held gate.

A writer that banks impulse while havok is held releases it all on resume, so each one must be
reached only from a root that checks WorldClock::Held(), directly or through DrivingPause::Prepare,
before it runs. Callers are found by scanning the sources, so a new call site is checked too."""
from pathlib import Path
import bisect
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
FILES = [ROOT / 'Drivables.cpp'] + sorted((ROOT / 'drivables').glob('*.cpp'))
KEYWORDS = {'if', 'for', 'while', 'switch', 'catch', 'return', 'sizeof', 'decltype', 'alignof', 'namespace'}

#writers that add force * dt to a body, by defining file and name
WRITERS = [
    ('HavokPhysics.cpp', 'HkApplySuspension'),
    ('HavokPhysics.cpp', 'HkApplySuspensionImpulse'),
    ('HavokPhysics.cpp', 'HkApplySnagAssist'),
    ('SupportRide.cpp', 'Apply'),
    ('TravelStop.cpp', 'Apply'),
    ('BeachedAssist.cpp', 'Push'),
    ('BoatRuntime.cpp', 'Step'),
    ('Plane.cpp', 'Step'),
    ('CarCrushClimb.cpp', 'TyreClimb'),
    ('RestingVehicle.cpp', 'SupportBumped'),
    ('TowJoint.cpp', 'RestOnTips'),
    ('TowJoint.cpp', 'UpdateJoint'),
]

#roots and the text that proves each one holds with the world before any writer runs
ROOTS = {
    ('Drivables.cpp', 'Drivables::UpdateDriving'): 'if (!PrepareDrivingFrame(frame)) return;',
    ('Drivables.cpp', 'Drivables::PrepareDrivingFrame'): 'if (!DrivingPause::Prepare(',
    ('DrivingPause.cpp', 'Drivables::DrivingPause::Prepare'): 'bool worldHeld = WorldClock::Held();',
    ('ParkedVehicles.cpp', 'Drivables::UpdateUnoccupiedCoast'): 'if (WorldClock::Held() ||',
    ('OneBody.cpp', 'Drivables::OneBody::UpdateBumped'): 'bool paused = WorldClock::Held();',
    ('Trailer.cpp', 'Drivables::Trailer::Update'): 'if (WorldClock::Held() ||',
}
VERBOSE = '-v' in sys.argv


def blank(text):
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',
                  lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text, flags=re.S)


def parse(text):
    """Function bodies as (start, end, qualified name, namespace) with lambdas folded into their owner."""
    spans, stack = [], []
    for i, c in enumerate(text):
        if c == '{':
            head = re.split(r'[;{}]', text[max(0, i - 400):i].rstrip())[-1]
            space = stack[-1][2] if stack else ''
            kind, name = None, None
            ns = re.search(r'\bnamespace\s+([\w:]+)\s*$', head)
            if ns:
                kind, space = 'ns', (space + '::' if space else '') + ns.group(1)
            else:
                m = re.search(r'([A-Za-z_][\w:]*)\s*\((?:[^()]|\([^()]*\))*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:->[^{]*)?$', head)
                if m and m.group(1).split('::')[-1] not in KEYWORDS and not re.search(r'\]\s*\([^)]*\)[^(]*$', head) \
                        and not re.search(r'=\s*[\w:]*\s*\([^)]*\)\s*$', head) and not any(s[1] == 'fn' for s in stack):
                    kind, name = 'fn', (space + '::' if space else '') + m.group(1)
            stack.append((i, kind, space, name))
        elif c == '}' and stack:
            start, kind, space, name = stack.pop()
            if kind == 'fn':
                spans.append((start, i, name, space))
    return spans


SOURCES = {}
for path in FILES:
    text = blank(path.read_text(errors='replace'))
    usings = set(re.findall(r'\busing\s+namespace\s+([\w:]+)\s*;', text))
    SOURCES[path.name] = (text, sorted(parse(text)), usings)


def owner(spans, pos):
    #function bodies never nest here, lambdas fold into their owner
    index = bisect.bisect_right(spans, (pos, float('inf'))) - 1
    return spans[index] if index >= 0 and spans[index][1] >= pos else None


def definitions(file, simple):
    text, spans, _ = SOURCES[file]
    found = {span[2] for span in spans if span[2].split('::')[-1] == simple}
    assert found, f'{file}: {simple} is not defined there'
    return found


DEFINED = {}
for _, spans, _ in SOURCES.values():
    for span in spans:
        space, _, simple = span[2].rpartition('::')
        DEFINED.setdefault(simple, set()).add(space)


def scopes(space):
    parts = space.split('::') if space else []
    return ['::'.join(parts[:n]) for n in range(len(parts), -1, -1)]


def resolve(qualifier, simple, space, usings):
    """The namespace a call from inside space binds to, innermost declaration first."""
    for scope in scopes(space):
        target = '::'.join(p for p in (scope, qualifier) if p)
        if target in DEFINED.get(simple, ()):
            return target
    for using in usings:
        target = '::'.join(p for p in (using, qualifier) if p)
        if target in DEFINED.get(simple, ()):
            return target
    return None


def callers(full):
    space, _, simple = full.rpartition('::')
    pattern = re.compile(r'(?<![\w.>])((?:\w+::)*)' + re.escape(simple) + r'\s*\(')
    found = set()
    for file, (text, spans, usings) in SOURCES.items():
        for m in pattern.finditer(text):
            span = owner(spans, m.start())
            if not span or span[2] == full:
                continue
            if resolve(m.group(1).rstrip(':'), simple, span[2].rpartition('::')[0], usings) == space:
                found.add((file, span[2], m.start()))
    return found


failures = []
GATES = {}
for (file, name), gate in ROOTS.items():
    text, spans, _ = SOURCES[file]
    bodies = [(start, end) for start, end, n, _ in spans if n == name]
    pattern = re.compile(r'\s*'.join(re.escape(part) for part in gate.split()))
    found = [m.end() for start, end in bodies for m in [pattern.search(text, start, end)] if m]
    if len(bodies) != 1 or len(found) != 1:
        failures.append(f'{file}: {name} has lost its gate "{gate}"')
    else:
        GATES[(file, name)] = found[0]

paths = 0
for file, simple in WRITERS:
    for full in definitions(file, simple):
        seen = set()
        todo = [(full, [f'{full} ({file})'])]
        while todo:
            node, chain = todo.pop()
            sites = callers(node)
            if not sites:
                failures.append(' <- '.join(chain) + ' has no gated caller')
            for caller_file, caller, offset in sorted(sites):
                key = (caller_file, caller)
                line = SOURCES[caller_file][0].count('\n', 0, offset) + 1
                step = chain + [f'{caller} ({caller_file}:{line})']
                if key in GATES:
                    if offset < GATES[key]:
                        failures.append(' <- '.join(step) + ' runs before the gate')
                        continue
                    paths += 1
                    if VERBOSE:
                        print(' <- '.join(step))
                    continue
                if key in seen:
                    continue
                seen.add(key)
                if len(step) > 14:
                    failures.append(' <- '.join(step) + ' is too deep to prove')
                    continue
                todo.append((caller, step))

assert not failures, '\n'.join(failures)
print(f'world hold wiring: {len(WRITERS)} force writers reach only gated roots over {paths} call paths PASS')
