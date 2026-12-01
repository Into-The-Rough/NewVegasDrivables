"""Seated rider identifiers before the hotrod-driver rename, and the rule mapping them.

Harnesses that splice code from commits older than the rename pass that text
through modernise() so both sides of a comparison use the current names."""
import re

RULES = [
    (re.compile(r'HotrodPlayerRest'), 'SeatedRiderRest'),
    (re.compile(r'hotrodPlayerRest'), 'seatedRiderRest'),
    (re.compile(r'HotrodDriver'), 'SeatedRider'),
    (re.compile(r'hotrodDriver'), 'seatedRider'),
    (re.compile(r'hotrodVehicle'), 'seatedRiderVehicle'),
]


def modernise(text):
    for pattern, replacement in RULES:
        text = pattern.sub(replacement, text)
    return text
