"""Check the native prefab and draw an approximate offline layout preview."""
from pathlib import Path
import xml.etree.ElementTree as ET
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
XML = ROOT / "mod/menus/prefabs/Drivables/DrivablesParachuteHUD.xml"
OUT = ROOT / "build/parachute_hud"


def main():
    panel = ET.parse(XML).getroot()
    assert panel.attrib["name"] == "vehParachuteHUD"
    assert panel.findtext("visible") == "0"
    width, height = int(panel.findtext("width")), int(panel.findtext("height"))
    assert width <= 300 and height <= 120
    names = [tile.attrib["name"] for tile in panel if "name" in tile.attrib]
    assert len(names) == len(set(names))
    for name in ("chuteMode", "chuteSpeed", "chuteDescent"):
        assert name in names
    for screen in ((1024, 768), (1280, 720), (1280, 960), (1920, 1080), (2560, 1080)):
        x = screen[0] - int(panel.findtext("x/sub"))
        y = screen[1] - int(panel.findtext("y/sub"))
        assert x >= 440 and y >= 0 and x + width <= screen[0] - 24
        assert y + height <= screen[1] - 120
    uio = ROOT / "mod/uio/public/DrivablesParachuteHUD.txt"
    assert uio.read_text().splitlines() == ["Drivables\\DrivablesParachuteHUD.xml::hudmainmenu", "true"]
    font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 17)
    states = (("CANOPY", "3.5 m/s", "3.5 m/s"),
              ("FAST DESCENT", "8.0 m/s", "8.0 m/s"),
              ("FREEFALL", "23.3 m/s", "20.0 m/s"),
              ("DIVE", "37.9 m/s", "36.0 m/s"))
    preview = Image.new("RGB", (width * 2 + 48, height * 2 + 64), (47, 53, 52))
    for index, state in enumerate(states):
        values = dict(zip(("chuteMode", "chuteSpeed", "chuteDescent"), state))
        rendered = Image.new("RGBA", (width, height))
        draw = ImageDraw.Draw(rendered)
        tiles = [tile for tile in panel if "name" in tile.attrib]
        for tile in sorted(tiles, key=lambda tile: int(tile.findtext("depth"))):
            x, y = int(tile.findtext("x")), int(tile.findtext("y"))
            color = tuple(int(tile.findtext(c)) for c in ("red", "green", "blue", "alpha"))
            if tile.tag == "image":
                texture = ROOT / "mod/textures" / tile.findtext("filename").replace("\\", "/")
                with Image.open(texture) as image:
                    assert image.format == "DDS" and image.mode == "RGBA"
                w, h = int(tile.findtext("width")), int(tile.findtext("height"))
                assert x >= 0 and y >= 0 and x + w <= width and y + h <= height
                draw.rectangle((x, y, x + w - 1, y + h - 1), fill=color)
            else:
                text = values.get(tile.attrib["name"], tile.findtext("string"))
                assert x + draw.textlength(text, font=font) <= width - 10
                draw.text((x, y), text, fill=color, font=font)
        preview.paste(rendered, (16 + (index % 2) * (width + 16), 16 + (index // 2) * (height + 24)), rendered)
    OUT.mkdir(parents=True, exist_ok=True)
    preview.save(OUT / "preview.png")
    print("PASS parachute HUD: UIO, tile names, textures and compass/AP clearance at five screen sizes")


if __name__ == "__main__":
    main()
