import argparse
import sys

import nifgen.formats.nif as NifFormat
from nifgen.formats.nif import classes as NifClasses


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    return parser.parse_args(args)


def main():
    args = parse_args()
    with open(args.input, "rb") as stream:
        data = NifFormat.NifFile.from_stream(stream)

    blocks = [block for root in data.roots for block in root.tree(unique=True)]
    rider = next(
        (
            block
            for block in blocks
            if isinstance(block, NifClasses.NiGeometry)
            and str(getattr(block, "name", "")) == "RiderProxy"
        ),
        None,
    )
    if rider is None:
        raise RuntimeError("RiderProxy geometry is missing")

    removed = 0
    for node in blocks:
        if not isinstance(node, NifClasses.NiNode):
            continue
        children = [child for child in node.children if child is not rider]
        if len(children) == len(node.children):
            continue
        removed += len(node.children) - len(children)
        node.num_children = len(children)
        node.reset_field("children")
        for index, child in enumerate(children):
            node.children[index] = child

    if removed != 1:
        raise RuntimeError(f"removed RiderProxy from {removed} child slots, expected one")
    data.validate()
    with open(args.output, "wb") as stream:
        data.write(stream)
    print("removed RiderProxy geometry")


if __name__ == "__main__":
    main()
