"""Build physical steel from the Hotrod's authored boot lid and handle."""

import build_highwayman_boot_prop as boot
from build_hotrod_boot import MODEL

PROP=0x000BBA
OUTPUT=MODEL.with_name('hotrod_bootprop.nif')
MARKER='HotrodBootDebris'


def add_record(manifest):
    boot.add_record(manifest,PROP,OUTPUT,'HotrodBoot')


if __name__=='__main__':boot.build(MODEL,OUTPUT,PROP,'HotrodBoot')
