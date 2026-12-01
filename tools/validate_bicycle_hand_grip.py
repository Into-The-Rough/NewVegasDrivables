import io
import re

import numpy as np
from scipy.spatial.transform import Rotation
from pyffi.formats.nif import NifFormat

from build_bicycle_hand_grip import ROOT, ARCHIVE, SOURCE, DIGITS
from bsa_archive import BSAReader


def read(raw):
    data = NifFormat.Data()
    data.read(io.BytesIO(raw))
    return data


def main():
    archive = BSAReader(ARCHIVE)
    sequence = read(archive.extract(SOURCE)).roots[0]
    source = {block.get_node_name().decode(): block.interpolator for block in sequence.controlled_blocks}
    skeleton = read(archive.extract("meshes/characters/_male/skeleton.nif"))
    bones = {node.name.decode(): node for node in skeleton.get_global_iterator()
             if isinstance(node, NifFormat.NiNode)}
    header = (ROOT / "drivables/BicycleHandPoseData.h").read_text()
    entries = re.findall(r'\{ "([^"]+)", \{ ([^}]+) \} \}', header)
    assert len(entries) == 30
    poses = {name: np.array([float(v.strip().removesuffix("f")) for v in values.split(",")]).reshape(3, 3)
             for name, values in entries}
    reflection = np.diag((1, 1, -1))
    minimum_axis_z = 1
    for digit in DIGITS:
        left, right = f"Bip01 L {digit}", f"Bip01 R {digit}"
        q = source[right].rotation
        native = Rotation.from_quat((q.x, q.y, q.z, q.w)).as_matrix()
        assert np.allclose(poses[right], native, atol=1e-8)
        left_bind = Rotation.from_matrix(np.array(bones[left].rotation.as_list()).T).as_matrix()
        right_bind = Rotation.from_matrix(np.array(bones[right].rotation.as_list()).T).as_matrix()
        assert np.allclose(left_bind.T @ poses[left],
                           reflection @ right_bind.T @ native @ reflection, atol=1e-8)
        for name in (left, right):
            matrix = poses[name]
            assert np.isfinite(matrix).all()
            assert np.allclose(matrix.T @ matrix, np.eye(3), atol=1e-8)
            assert abs(np.linalg.det(matrix)-1) < 1e-8
        if digit.startswith("Finger"):
            bind = np.array(bones[right].rotation.as_list()).T
            curl = Rotation.from_matrix(bind.T @ poses[right]).as_rotvec()
            axis_z = curl[2] / np.linalg.norm(curl)
            minimum_axis_z = min(minimum_axis_z, axis_z)
            assert axis_z > 0.99, (right, "unexpected flexion axis")
    print(f"passed: 30 native/mirrored digit rotations; finger flexion +Z, minimum axis Z {minimum_axis_z:.6f}")


if __name__ == "__main__":
    main()
