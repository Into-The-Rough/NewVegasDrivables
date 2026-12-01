def valid_hulk_collision(collisions, bodies, boxes):
    if len(collisions) != 1 or len(bodies) != 1:
        return False
    target = collisions[0].target
    name = target.name if target is not None else ""
    if isinstance(name, bytes):
        name = name.decode()
    if str(name) != "DrivablesDynamicWreck":
        #the source export is still a box before the final dynamic-wreck pass
        return len(boxes) == 1
    body = bodies[0]
    return (not boxes and int(body.motion_system) == 3
        and int(body.quality_type) == 5 and float(body.mass) > 0
        and int(getattr(body.shape, "num_sub_shapes", 0)) == 8
        and int(collisions[0].flags) == 13)
