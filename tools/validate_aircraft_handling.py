import re


def validate_aircraft_handling(root, parser, only=None):
    source = (root / "dynamics/PlaneSpec.h").read_text(encoding="utf-8")
    source = re.sub(r"//[^\n]*", "", source)
    aircraft = dict(re.findall(r"inline constexpr Aircraft (\w+)\s*=\s*\{(.*?)\};", source, re.S))
    profiles = {"Vehicle36": "kSmallPlane", "Vehicle37": "kB29",
                "Vehicle45": "kBiplane", "Vehicle51": "kFighterJet"}
    turn_rates = {"kSmallPlane": (4.0, 1.2, 2.5), "kB29": (0.0, 0.0, 0.0),
                  "kBiplane": (5.0, 1.6, 2.5), "kFighterJet": (3.5, 1.2, 2.5)}
    if set(aircraft) != set(profiles.values()):
        raise AssertionError("aircraft handling validator needs the complete native fleet")
    for section, name in profiles.items():
        if only and section not in only:
            continue
        body = aircraft[name]
        form = int(body.split(",", 1)[0].strip(), 0)
        assert parser[section]["sForm"].upper() == f"New Vegas Drivables.esm|{form:06X}".upper(), section
        assert parser[section].getint("bFixedWing") == 1, section
        #the three rate-law values sit between dialKnots and fixedGear, before the damage zones
        rates = re.search(r"\b(?:true|false)\s*,\s*([\d.f]+)\s*,\s*([\d.f]+)\s*,\s*([\d.f]+)\s*,\s*(?:true|false)\s*,\s*\{\s*\{", body)
        assert rates, f"{section}: native flight-control fields were not found"
        actual = tuple(float(value.rstrip("f")) for value in rates.groups())
        expected = turn_rates[name]
        assert actual == expected, f"{section}: automatic turn-back rates {actual}, expected {expected}"
        shortcuts = re.search(r"k\w+Names\s*(?:,\s*(true|false))?\s*(?:,\s*[\d.f]+)?\s*$", body)
        assert shortcuts, f"{section}: native stunt-shortcut field was not found"
        assert (shortcuts[1] == "true") == (name == "kBiplane"), f"{section}: only the biplane has manual stunt handling and shortcuts"
