"""Builds the F10 showroom studio: a camera and three omni lights, no geometry.

usage: make_showroom_nif.py <template.nif> <out.nif>
the template supplies a known-good FNV header and the NiCamera/NiPointLight blocks
(the DartsNVSE board works), everything else is dropped.
"""
import sys
from pyffi.formats.nif import NifFormat

# the vehicle is scaled to a 100 unit bound radius, lights sit around it
LIGHTS = [
    ("Key", (-220.0, -260.0, 220.0), 1.3, (1.0, 0.94, 0.85)),
    ("Fill", (260.0, -180.0, 60.0), 0.55, (0.7, 0.78, 0.9)),
    ("Rim", (0.0, 300.0, 240.0), 0.9, (1.0, 1.0, 1.0)),
]


def main(template, out):
    data = NifFormat.Data()
    with open(template, "rb") as f:
        data.read(f)
    root = data.roots[0]
    camera = next(c for c in root.children if c and isinstance(c, NifFormat.NiCamera))
    lights = [c for c in root.children if c and isinstance(c, NifFormat.NiPointLight)]
    if len(lights) < len(LIGHTS):
        raise SystemExit("template needs %d point lights" % len(LIGHTS))
    root.name = b"Showroom"
    camera.name = b"object1"
    for light, (name, pos, dimmer, colour) in zip(lights, LIGHTS):
        light.name = name.encode()
        light.translation.x, light.translation.y, light.translation.z = pos
        light.dimmer = dimmer
        light.diffuse_color.r, light.diffuse_color.g, light.diffuse_color.b = colour
        light.specular_color.r, light.specular_color.g, light.specular_color.b = colour
        light.constant_attenuation, light.linear_attenuation, light.quadratic_attenuation = 1.0, 0.0, 0.0
    kept = [camera] + lights[:len(LIGHTS)]
    root.num_children = len(kept)
    root.children.update_size()
    for i, child in enumerate(kept):
        root.children[i] = child
    root.num_effects = 0
    root.effects.update_size()
    root.num_properties = 0
    root.properties.update_size()
    root.collision_object = None
    with open(out, "wb") as f:
        data.write(f)
    check = NifFormat.Data()
    with open(out, "rb") as f:
        check.read(f)
    print("wrote", out, [(type(b).__name__, b.name) for b in check.blocks if hasattr(b, "name")])


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
