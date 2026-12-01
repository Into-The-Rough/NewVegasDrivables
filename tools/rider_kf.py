def strip_weapon_track(sequence):
    #native draw/holster clips own this node's transform and reparent text keys.
    removed = 0
    for index in range(len(sequence.controlled_blocks) - 1, -1, -1):
        if sequence.controlled_blocks[index].get_node_name() == b"Weapon":
            sequence.controlled_blocks.pop(index)
            removed += 1
    sequence.num_controlled_blocks = len(sequence.controlled_blocks)
    return removed
