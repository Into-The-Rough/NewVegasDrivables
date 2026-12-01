"""Offline cyclic pose interpolation and steering presentation studies."""
import math

from mathutils import Matrix, Quaternion, Vector

import render_hap_horse_rider_composite as composite


def hermite(a, b, da, db, t):
    return a * (2*t**3 - 3*t*t + 1) + b * (-2*t**3 + 3*t*t) \
        + da * (t**3 - 2*t*t + t) + db * (t**3 - t*t)


class Cycle:
    def __init__(self, armature, action):
        start, end = composite.frame_range(action)
        self.count = round(end - start)
        self.seconds = (end - start) / 30
        self.rows = [composite.sample_basis(armature, action, start + (end-start)*i/self.count)
                     for i in range(self.count + 1)]
        self.parts = {}
        for name in self.rows[0]:
            rows = [row[name].decompose() for row in self.rows[:-1]]
            reference = rows[0][1]
            self.parts[name] = [(p, Vector(tuple(-q if q.dot(reference) < 0 else q)), s) for p, q, s in rows]

    @classmethod
    def fitted(cls, rows):
        result = cls.__new__(cls)
        result.rows = rows + [rows[0]]
        result.count = len(rows)
        result.seconds = 2/3
        return result

    def sample(self, phase, repair=False):
        x = (phase % 1) * self.count
        index, t = math.floor(x), x % 1
        if not repair or 1 <= x <= self.count-1:
            return blend([self.rows[index], self.rows[index+1]], [1-t, t])
        result = {}
        for name, parts in self.parts.items():
            #bridge only the wrap neighbourhood; retain the other authored key poses
            lo, hi, length = self.count-1, 1, 2
            u = (x + 1 if x < 1 else x - lo) / length
            values = []
            for channel in range(3):
                a, b = parts[lo][channel], parts[hi][channel]
                da = (parts[lo][channel] - parts[(lo-1) % self.count][channel]) * length
                db = (parts[(hi+1) % self.count][channel] - parts[hi][channel]) * length
                values.append(hermite(a, b, da, db, u))
            result[name] = Matrix.LocRotScale(values[0], Quaternion(values[1]).normalized(), values[2])
        return result


def blend(poses, weights):
    result = {}
    reference = poses[max(range(len(weights)), key=weights.__getitem__)]
    for name in reference:
        position, scale = Vector(), Vector()
        quaternion = Vector((0, 0, 0, 0))
        pivot = reference[name].to_quaternion()
        for pose, weight in zip(poses, weights):
            if weight <= 0:
                continue
            p, q, s = pose[name].decompose()
            if pivot.dot(q) < 0:
                q.negate()
            position += p * weight
            scale += s * weight
            quaternion += Vector(tuple(q)) * weight
        result[name] = Matrix.LocRotScale(position, Quaternion(quaternion).normalized(), scale)
    return result


class CurveWeights:
    def __init__(self):
        self.value = self.velocity = 0
        self.current = [1, 0, 0]
        self.start = self.current[:]
        self.destination = 0
        self.elapsed = 1

    def step(self, yaw_rate, desired_side, dt):
        cap = 60 * (1 - (1-.55)*336/708.75)
        target = max(-1, min(1, yaw_rate/cap))
        omega = 20
        error = self.value - target
        correction = self.velocity + omega * error
        decay = math.exp(-omega*dt)
        self.value = target + (error + correction*dt)*decay
        self.velocity = (self.velocity - omega*correction*dt)*decay
        study = [1-abs(self.value), max(-self.value, 0), max(self.value, 0)]
        destination = 1 if desired_side < 0 else 2 if desired_side > 0 else 0
        if self.elapsed >= 20/30 and destination != self.destination:
            self.start = self.current[:]
            self.destination = destination
            self.elapsed = 0
        self.elapsed += dt
        fraction = min(1, self.elapsed/(20/30))
        self.current = [(1-fraction)*weight + fraction*float(i == self.destination)
                        for i, weight in enumerate(self.start)]
        return self.current[:], study
