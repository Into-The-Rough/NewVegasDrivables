"""Fit the fixed windscreen header and footwell kick panel to the DeSoto."""
import numpy as np

from build_boat02 import geometry
from build_vertibird_onebody import find


def install(root):
    body = find(root, 'Body')
    shell = find(body, 'DeSotoBody')
    glass = find(body, 'DeSotoGlass_Front')
    firewall = find(body, 'DeSotoFirewall')
    shell_points = np.array([point.as_list() for point in shell.data.vertices])
    glass_points = np.array([point.as_list() for point in glass.data.vertices])
    lower = np.unique(glass_points[glass_points[:, 2] > 100], axis=0)
    lower = lower[np.argsort(lower[:, 1])]
    rim = [(37.66, -59.70, 106.50), (39.10, -42.84, 112.43), (42.51, -16.69, 115.18),
           (43.07, 0, 115.63), (42.51, 16.69, 115.18), (39.10, 42.84, 112.43),
           (37.66, 59.70, 106.50)]
    assert len(lower) == len(rim)
    upper = []
    for station in rim:
        distance = np.linalg.norm(shell_points - station, axis=1)
        if distance.min() > .05:
            raise ValueError(f'DeSoto headliner edge missing at {station}')
        upper.append(shell_points[distance.argmin()])
    strip = [point for pair in zip(lower, upper) for point in pair]
    triangles = []
    for i in range(0, len(strip) - 2, 2):
        triangles.extend(((i, i + 1, i + 2), (i + 1, i + 3, i + 2)))
    kick = [(66.75, 69, 22.2), (76.4, 66.95, 22.2), (76.4, 66.95, 73.2),
            (66.75, 69, 73.2)]
    for name, points, faces in [('DeSotoWindscreenHeader', strip, triangles),
                                ('DeSotoDriverKickPanel', kick, [(0, 1, 2), (0, 2, 3)])]:
        existing = find(body, name)
        if existing:
            body.remove_child(existing)
        body.add_child(geometry(name, points, faces, firewall.get_properties()))
