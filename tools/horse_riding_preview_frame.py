"""Offline model of HorseMount's settled saddle attachment, in Ni coordinates."""
import math

from mathutils import Matrix, Vector
from bpy_extras.io_utils import axis_conversion


def z_rotation(angle):
    #0x4a0c90 writes [cos,sin,0; -sin,cos,0; 0,0,1], verified in pc ida
    return Matrix.Rotation(-angle, 3, 'Z')


def wrap(angle):
    return (angle + math.pi) % (2 * math.pi) - math.pi


def node_matrix(armature, name):
    axes = armature.data.nif_armature
    correction = axis_conversion(axes.axis_forward, axes.axis_up).to_4x4()
    return armature.matrix_world @ armature.pose.bones[name].matrix @ correction


def saddle_heading(rotation, fallback):
    x, y = rotation[0][2], rotation[1][2]
    return math.atan2(y, -x) if x * x + y * y >= .25 else fallback


def axis_component(matrix, axis, scale, limit):
    angle = math.acos(max(-1, min(1, (sum(matrix[i][i] for i in range(3)) - 1) * .5)))
    direction = Vector((matrix[2][1] - matrix[1][2], matrix[0][2] - matrix[2][0],
                        matrix[1][0] - matrix[0][1]))
    if angle < 1e-4 or direction.length < 1e-6 or axis.length < 1e-6:
        return Matrix.Identity(3)
    angle *= direction.normalized().dot(axis.normalized())
    return Matrix.Rotation(max(-limit, min(limit, angle * scale)), 3, axis.normalized())


class SaddleFrame:
    def __init__(self, idle_saddle, profile):
        self.bias = wrap(saddle_heading(idle_saddle.to_3x3(), 0))
        self.follow = abs(self.bias) < math.pi / 4
        self.bind = idle_saddle.to_3x3().copy()
        self.trim = Vector(tuple(profile.getfloat(key) for key in
                                 ('fRiderSideOffset', 'fRiderFwdOffset', 'fRiderZOffset')))
        self.yaw = math.radians(profile.getfloat('fMountRiderYaw', fallback=0))
        self.tilt = max(0, min(1.5, profile.getfloat('fMountRiderTilt', fallback=1)))

    def placement(self, saddle, heading=0, terrain=None):
        terrain = terrain if terrain is not None else Matrix.Identity(3)
        flat = terrain.transposed() @ saddle.to_3x3()
        yaw = wrap(saddle_heading(flat, heading) - self.bias) if self.follow else heading
        rotation = terrain @ z_rotation(yaw + self.yaw)
        if self.follow and self.tilt > 0:
            full = saddle.to_3x3() @ self.bind.transposed() @ z_rotation(self.yaw)
            rotation = axis_component(full @ rotation.transposed(), rotation.col[0], self.tilt, .9) @ rotation
        result = rotation.to_4x4()
        result.translation = saddle.translation + rotation @ self.trim
        return result

    def place_rider(self, rider, saddle, heading=0, terrain=None):
        rider.matrix_world = Matrix.Identity(4)
        wrapper = node_matrix(rider, 'Bip01 NonAccum')
        target = self.placement(saddle, heading, terrain)
        #cancel imported ancestry; the runtime writes NonAccum at zero with z(-pi/2)
        rider.matrix_world = target @ z_rotation(-math.pi / 2).to_4x4() @ wrapper.inverted()
        return target
