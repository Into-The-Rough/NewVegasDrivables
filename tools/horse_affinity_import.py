"""Keep the affinity study's Niftools quaternion curves on one hemisphere."""
import math


def continuous_quaternions(action):
    groups = []
    for layer in action.layers:
        for strip in layer.strips:
            for bag in strip.channelbags:
                channels = {}
                for curve in bag.fcurves:
                    if not curve.data_path.endswith('rotation_quaternion'):
                        continue
                    group = channels.setdefault(curve.data_path, {})
                    if curve.array_index in group:
                        raise ValueError(f'{curve.data_path}: duplicate quaternion component')
                    group[curve.array_index] = curve
                for path, group in channels.items():
                    if set(group) != {0, 1, 2, 3}:
                        raise ValueError(f'{path}: expected four quaternion curves')
                    curves = [group[index] for index in range(4)]
                    count = len(curves[0].keyframe_points)
                    if not count or any(len(curve.keyframe_points) != count for curve in curves):
                        raise ValueError(f'{path}: quaternion key counts differ or are empty')
                    previous_time = None
                    for index in range(count):
                        keys = [curve.keyframe_points[index] for curve in curves]
                        time = float(keys[0].co.x)
                        if not math.isfinite(time) or any(
                                not math.isfinite(key.co.x) or abs(key.co.x - time) > 1e-7
                                for key in keys):
                            raise ValueError(f'{path}: quaternion key times do not align')
                        if previous_time is not None and time <= previous_time:
                            raise ValueError(f'{path}: quaternion key times must increase')
                        previous_time = time
                        values = [float(key.co.y) for key in keys]
                        if not all(math.isfinite(value) for value in values) or sum(
                                value * value for value in values) < 1e-12:
                            raise ValueError(f'{path}: invalid quaternion key')
                        if any(not math.isfinite(value) for key in keys
                               for value in (key.handle_left.y, key.handle_right.y)):
                            raise ValueError(f'{path}: invalid quaternion handle')
                    groups.append(curves)
    flipped = 0
    minimum_dot = 1.0
    for curves in groups:
        previous = None
        for index in range(len(curves[0].keyframe_points)):
            keys = [curve.keyframe_points[index] for curve in curves]
            values = [float(key.co.y) for key in keys]
            dot = sum(a * b for a, b in zip(previous, values)) if previous else 1.0
            if dot < 0:
                #niftools' matrix conversion can flip q while its scalar fcurves interpolate linearly.
                for key in keys:
                    value, left, right = key.co.y, key.handle_left.y, key.handle_right.y
                    key.co.y = -value
                    key.handle_left.y = -left
                    key.handle_right.y = -right
                values = [-value for value in values]
                dot = -dot
                flipped += 1
            if previous:
                length = math.sqrt(sum(value * value for value in previous)
                                   * sum(value * value for value in values))
                minimum_dot = min(minimum_dot, dot / length)
            previous = values
        for curve in curves:
            curve.update()
    return {'quaternion_channels': len(groups), 'flipped_keys': flipped,
            'minimum_adjacent_dot': minimum_dot}
