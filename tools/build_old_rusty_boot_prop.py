"""Build Old Rusty's detached lid with the same physical contract as the Highwayman."""

import build_highwayman_boot_prop as boot
from build_old_rusty_boot import MODEL

PROP = 0x000BB9
OUTPUT = MODEL.with_name('old_rusty_car_bootprop.nif')
MARKER = 'OldRustyBootDebris'


def add_record(manifest):
    boot.add_record(manifest,PROP,OUTPUT,'OldRustyBoot')


if __name__ == '__main__':
    boot.build(MODEL,OUTPUT,PROP,'OldRustyBoot')
