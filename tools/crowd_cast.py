#the race crowd cast: twelve people, what they wear and which vanilla clips play each role.
#read by bake_crowd_figures.py (skinned near figures, bone tracks) and bake_spectator_sprites.py (far sprites)
IDLES = "meshes\\characters\\_male\\idleanims\\"
LOCOMOTION = "meshes\\characters\\_male\\locomotion\\"

#loop roles cycle, one-shot roles play once and hold their last frame
LOOP_ROLES = ("idle", "cheer", "run", "sit")
ONESHOT_ROLES = ("duck", "rise", "sitdown")
#roles the far sprites carry, the rest only happen near the camera
SPRITE_ROLES = ("idle", "cheer", "sit", "rise")


def clip(name):
    return name if "\\" in name else IDLES + name


#bench figures sit between cars, rise to cheer and sit back down
FIGURES = [
    {"sex": "male", "npc": "0002a7e5", "outfit": r"meshes\armor\ncr_civillian\ncr_civ_01_m.nif",
     "hair": r"meshes\characters\hair\hairafricanamericanbase.nif", "hair_colour": (28, 24, 22), "hat": None,
     "idle": "lookingaround.kf", "cheer": "cheeringbotharmsup.kf"},
    {"sex": "male", "npc": "00099d05", "outfit": r"meshes\armor\wastelandsettler02\m\outfit.nif",
     "hair": r"meshes\characters\hair\hairbase.nif", "hair_colour": (150, 110, 60),
     "hat": r"meshes\armor\headgear\cowboyhat\cowboyhat.nif",
     "idle": "dialogarmscrossedlistena.kf", "cheer": "cheeringclapping.kf", "bench": "sitchairrelaxa.kf"},
    {"sex": "female", "npc": "0015f92c", "outfit": r"meshes\armor\1950stylecasual01\f\outfit.nif",
     "hair": r"meshes\characters\hair\hairwastelandf.nif", "hair_colour": (95, 45, 25), "hat": None,
     "idle": "drinkingstandinga.kf", "cheer": "cheeringonearmup.kf", "bench": "chairfemalesittinga.kf"},
    {"sex": "male", "npc": "0014e83c", "outfit": r"meshes\armor\ncr_civillian\ncr_civ_02_m.nif",
     "hair": r"meshes\characters\hair\hairmessy01.nif", "hair_colour": (60, 40, 25),
     "hat": r"meshes\armor\headgear\ncr_civillian\ncr_civ_h1.nif",
     "idle": "smokingstanding.kf", "cheer": "bdayclapcheera.kf"},
    {"sex": "female", "npc": "0015e595", "outfit": r"meshes\armor\wastelandclothing02\outfitf.nif",
     "hair": r"meshes\characters\hair\hairfemaleb.nif", "hair_colour": (20, 16, 14), "hat": None,
     "idle": "ttphappyarmsloosetalka.kf", "cheer": "cheeringclapping.kf", "bench": "chairfemaletalka.kf"},
    {"sex": "male", "npc": "00165067", "outfit": r"meshes\armor\wastelandmerchant01\outfit.nif",
     "hair": r"meshes\characters\hair\hairbuzzcut.nif", "hair_colour": (40, 30, 22),
     "hat": r"meshes\armor\headgear\wastelandmerchant\hatwastelandmerchant.nif",
     "idle": "lookingaround.kf", "cheer": "bdaycheera.kf"},
    {"sex": "female", "npc": "00165073", "outfit": r"meshes\armor\ncr_civillian\ncr_civ_03_f.nif",
     "hair": r"meshes\characters\hair\hairbun.nif", "hair_colour": (120, 80, 40),
     "hat": r"meshes\armor\headgear\cowboyhat\cowboyhat2.nif",
     "idle": "dialogarmscrossedlistena.kf", "cheer": "bdayclapcheerb.kf"},
    {"sex": "male", "npc": "0015e593", "outfit": r"meshes\armor\wastelandclothing04\outfitm.nif",
     "hair": r"meshes\characters\hair\hairspikey.nif", "hair_colour": (25, 20, 18), "hat": None,
     "idle": "talk_relaxed.kf", "cheer": "cheeringclappingnorarmsup.kf", "bench": "sitchairtalka.kf"},
    {"sex": "female", "npc": "0015e590", "outfit": r"meshes\armor\1950stylecasual02\outfitf.nif",
     "hair": r"meshes\characters\hair\haircurlyf.nif", "hair_colour": (30, 22, 18), "hat": None,
     "idle": "lookingaround.kf", "cheer": "cheeringbotharmsup.kf"},
    {"sex": "male", "npc": "00152e01", "outfit": r"meshes\armor\wastelandsettler01\m\outfit.nif",
     "hair": r"meshes\characters\hair\hairwastelandm.nif", "hair_colour": (110, 85, 55),
     "hat": r"meshes\armor\headgear\wastelandchild05\hatbaseballcapadult.nif",
     "idle": "drinkingstandinga.kf", "cheer": "cheeringonearmup.kf"},
    {"sex": "female", "npc": "00122bbd", "outfit": r"meshes\armor\wastelandclothing05\outfitf.nif",
     "hair": r"meshes\characters\hair\hairmessy02f.nif", "hair_colour": (70, 45, 25), "hat": None,
     "idle": "ttphappyarmsloosetalka.kf", "cheer": "bdayclapcheerc.kf"},
    {"sex": "male", "npc": "00162218", "outfit": r"meshes\armor\ncr_gambler\ncr_gambler_m02.nif",
     "hair": r"meshes\characters\hair\haircombover.nif", "hair_colour": (60, 55, 50),
     "hat": r"meshes\armor\headgear\1950stylehat\m\suithat.nif",
     "idle": "smokingstanding.kf", "cheer": "bdayclapcheerd.kf"},
]

SHARED = {
    "male": {"run": LOCOMOTION + "1hpfastforward.kf", "duck": "3rdp_cowering.kf",
             "rise": "chair_forwardexit.kf", "sitdown": "chair_forwardenter.kf"},
    "female": {"run": LOCOMOTION + "female\\mtfastforward.kf", "duck": "3rdp_cowering.kf",
               "rise": "chair_forwardexit.kf", "sitdown": "chair_forwardenter.kf"},
}


def roles(figure):
    out = {"idle": clip(figure["idle"]), "cheer": clip(figure["cheer"])}
    shared = SHARED[figure["sex"]]
    out["run"] = clip(shared["run"])
    out["duck"] = clip(shared["duck"])
    if figure.get("bench"):
        out["sit"] = clip(figure["bench"])
        out["rise"] = clip(shared["rise"])
        out["sitdown"] = clip(shared["sitdown"])
    return out
