"""Project native needle readings onto the printed scales in the shipped Flea."""
from pathlib import Path
import math
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_vertibird_onebody import find, load
from pyffi.formats.nif import NifFormat as N


def policy_samples():
    with tempfile.TemporaryDirectory() as directory:
        binary = Path(directory) / "instruments"
        subprocess.run(["g++", "-std=c++17", str(ROOT / "tests/FleetInstrumentsHarness.cpp"), "-o", binary], check=True)
        rows = subprocess.check_output([binary], text=True).splitlines()
    return [[(float(value), float(angle)) for rig, dial, value, angle in map(str.split, rows)
             if rig == "golf_cart" and int(dial) == index] for index in range(3)]


def validate():
    mod = ROOT / "mod"
    root = load(mod / "meshes/drivables/fusion_flea/fusion_flea_onebody.nif").roots[0]
    face = find(root, "FleaGaugeFaces")
    shader, = [p for p in face.properties if isinstance(p, N.BSShaderPPLightingProperty)]
    assert not shader.shader_flags.sf_specular
    atlas = np.array(Image.open(mod / shader.texture_set.textures[0].decode().replace("\\", "/")).convert("RGB"))
    p = np.array([(*v.as_list(), 1) for v in face.data.vertices]) @ np.array(face.get_transform(root).as_list())
    uv = np.array([(t.u, t.v) for t in face.data.uv_sets[0]])
    names = ("Speed", "Rpm", "Fuel")
    pivots = [find(root, "Roadgolf_cart_" + name) for name in names]
    bases = [np.array(pivot.get_transform(root).as_list()) for pivot in pivots]
    nearest = np.linalg.norm(p[:, None, :3] - np.array(bases)[None, :, 3, :3], axis=2).argmin(1)
    for i, (pivot, basis, samples) in enumerate(zip(pivots, bases, policy_samples())):
        assert len(samples) == 7 and pivot.flags & 1 and pivot.rotation.is_identity()
        assert np.linalg.det(basis[:3, :3]) > .999 and basis[1, 1] > .99 and basis[2, 2] > .85
        needle, = pivot.children
        verts = np.array([v.as_list() for v in needle.data.vertices])
        tip = verts[verts[:, 2].argmax()]
        local = (p[nearest == i] @ np.linalg.inv(basis))[:, :3]
        radius = np.linalg.norm(local[:, 1:], axis=1).max()
        assert max(abs(local[:, 0])) < .001 and max(verts[:, 0]) < -.01
        assert abs(tip[1]) < .001 and radius * .8 < tip[2] < radius
        plane = np.column_stack((local[:, 1:], np.ones(len(local))))
        pixels = uv[nearest == i] * (atlas.shape[1], atlas.shape[0])
        mapping = np.linalg.lstsq(plane, pixels, rcond=None)[0]
        np.testing.assert_allclose(plane @ mapping, pixels, atol=.002)
        assert mapping[0, 0] < 0 and mapping[1, 1] < 0, names[i] + " reversed print"
        assert abs(mapping[0, 1]) < .001 and abs(mapping[1, 0]) < .001

        def sample(y, z):
            x, row = np.rint(np.array((y, z, 1)) @ mapping).astype(int)
            return atlas[row, x].astype(float)

        for value, angle in samples:
            c, s = math.cos(-angle), math.sin(-angle)
            native = np.array([[1, 0, 0], [0, c, s], [0, -s, c]])
            pointer = tip @ native.T
            np.testing.assert_allclose(math.atan2(-pointer[1], pointer[2]), angle, atol=.001)
            if names[i] == "Fuel" and not any(abs(value - level) < .001 for level in (0, .5, 1)):
                continue
            direction = pointer[1:] / np.linalg.norm(pointer[1:])
            ink = np.array([sample(*(direction * radius * r)) for r in np.linspace(.84, .93, 13)])
            assert ink[:, 0].max() > 150, (names[i], value, "pointer misses printed tick")
        for angle in np.linspace(0, 2 * math.pi, 120, endpoint=False):
            for length in (.20, .30, .40):
                pixel = sample(radius * length * math.sin(angle), radius * length * math.cos(angle))
                assert pixel[0] - pixel[1] < 45, (names[i], "baked coloured pointer")
    print("Flea: 3 live pivots, upright faces and clockwise needles on the native printed scales")


if __name__ == "__main__":
    validate()
