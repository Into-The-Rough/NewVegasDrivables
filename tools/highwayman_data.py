MATERIALS = (
	"Black",
	"Chair",
	"Front_lifgt",
	"Humber",
	"Interior",
	"Korpus",
	"Lighht",
	"Material_002",
	"Material_003",
	"Material_005",
	"Material_006",
	"Material_007",
	"Material_008",
	"Material_009",
	"Metal",
	"Metalbump",
	"Obvodkak",
	"Reshetaka",
	"Torpeda",
	"Truba",
	"Wheel",
)

#the chrome and glass sets get a finish of their own, every other set is used as painted,
#bullet holes and all
MATERIAL_CLASSES = {
	"chrome": ("Metalbump", "Obvodkak", "Reshetaka", "Metal", "Material_003", "Material_005",
		"Material_006", "Lighht", "Wheel", "Black"),
	"glass": ("Material_009",),
}


def material_class(material):
	return next((kind for kind, members in MATERIAL_CLASSES.items() if material in members), "source")


ATLAS_SIZE = 4096
ATLAS_PADDING = 8
ATLAS_LAYOUTS = (
	("Korpus", "Metalbump", "Obvodkak", "Reshetaka"),
	("Material_002", "Material_003", "Interior", "Chair"),
	("Material_009", "Truba", "Metal", "Wheel"),
	("Black", "Front_lifgt", "Humber", "Lighht", "Material_005", "Material_006",
		"Material_007", "Material_008", "Torpeda"),
)
GLASS_MATERIAL = "Material_009"


def atlas_index(material):
	return next(index for index, materials in enumerate(ATLAS_LAYOUTS) if material in materials)


def atlas_box(material):
	atlas = atlas_index(material)
	materials = ATLAS_LAYOUTS[atlas]
	columns = 2 if len(materials) == 4 else 3
	cell = ATLAS_SIZE // columns
	index = materials.index(material)
	column = index % columns
	row = index // columns
	return atlas, column * cell, row * cell, cell, cell


def atlas_uv(material, uv):
	_, left, top, width, height = atlas_box(material)
	inner_width = width - ATLAS_PADDING * 2
	inner_height = height - ATLAS_PADDING * 2
	u, v = uv
	return (
		(left + ATLAS_PADDING + u * inner_width) / ATLAS_SIZE,
		1.0 - (top + ATLAS_PADDING + (1.0 - v) * inner_height) / ATLAS_SIZE,
	)
