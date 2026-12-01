import argparse

from PIL import Image, ImageChops, ImageEnhance


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--basecolor", required=True)
    parser.add_argument("--normal", required=True)
    parser.add_argument("--orm", required=True)
    parser.add_argument("--diffuse", required=True)
    parser.add_argument("--normal-gloss", required=True)
    args = parser.parse_args()

    base = Image.open(args.basecolor).convert("RGB")
    normal = Image.open(args.normal).convert("RGB")
    orm = Image.open(args.orm).convert("RGB")
    ao, roughness, _ = orm.split()

    softened_ao = ImageEnhance.Contrast(ao).enhance(0.5)
    diffuse = ImageChops.multiply(base, Image.merge("RGB", (softened_ao,) * 3))
    diffuse.save(args.diffuse, optimize=True)

    gloss = ImageChops.invert(roughness)
    normal.putalpha(gloss)
    normal.save(args.normal_gloss, optimize=True)


if __name__ == "__main__":
    main()
