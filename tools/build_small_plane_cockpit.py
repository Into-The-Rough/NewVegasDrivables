"""Author four mechanical instruments and switchable warm face illumination."""
import math
import random
from pathlib import Path
from texture_finish import finish
from PIL import Image, ImageDraw, ImageFont
from build_boat02 import box, geometry, private_shader
from build_vertibird_onebody import find, make_node
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
TEXTURES = ROOT / 'mod/textures/drivables/smallplane'
DIALS = [('Speed', 'SPEED', 'KT', [str(n) for n in range(0, 181, 30)]),
         ('Height', 'HEIGHT', 'm AGL', [str(n) for n in range(0, 501, 100)]),
         ('Heading', 'HEADING', '', ['N', 'E', 'S', 'W']),
         ('Climb', 'CLIMB', 'm/s', ['-10', '-5', '0', '+5', '+10'])]


def textures():
    TEXTURES.mkdir(parents=True, exist_ok=True)
    font_path = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'
    font = ImageFont.truetype(font_path, 19)
    small = ImageFont.truetype(font_path, 15)
    preview = Image.new('RGB', (1024, 512))
    for index, (name, title, unit, labels) in enumerate(DIALS):
        for night in (False, True):
            image = Image.new('RGB', (256, 256))
            rng = random.Random(43 + index)
            image.putdata([(v, v, v) if not night else (v, int(v*.68), int(v*.3))
                           for v in (rng.randrange(12, 20) for _ in range(256*256))])
            draw = ImageDraw.Draw(image)
            ink = (200, 184, 143) if not night else (220, 131, 43)
            draw.ellipse((3, 3, 253, 253), outline=(58, 54, 45), width=7)
            draw.ellipse((12, 12, 244, 244), outline=ink, width=2)
            compass = name == 'Heading'
            count = 36 if compass else (len(labels)-1)*5
            for tick in range(count if compass else count+1):
                angle = math.radians(tick*360/count if compass else -120+tick*240/count)
                major = tick % (9 if compass else 5) == 0
                def point(radius):
                    return (128 + math.sin(angle)*radius, 128 - math.cos(angle)*radius)
                draw.line([point(106), point(91 if major else 99)], fill=ink, width=3 if major else 2)
                if major:
                    label = labels[tick//(9 if compass else 5)]
                    draw.text(point(77), label, font=font, anchor='mm', fill=ink)
            draw.text((128, 173), title, font=small, anchor='mm', fill=ink)
            draw.text((128, 191), unit, font=small, anchor='mm', fill=ink)
            preview.paste(image, (index*256, 256 if night else 0))
            image.save(TEXTURES / (name.lower() + ('_lit' if night else '') + '.dds'))
            finish(TEXTURES / (name.lower() + ('_lit' if night else '') + '.dds'), 'mips')
    Image.new('RGB', (4, 4), (220, 184, 120)).save(TEXTURES / 'needle.dds')
    Image.new('RGB', (4, 4), (128, 128, 255)).save(TEXTURES / 'flat_n.dds')
    output = ROOT / 'build/plane_navigation'
    output.mkdir(parents=True, exist_ok=True)
    preview.save(output / 'dial_faces.png')


def properties(source, filename, night):
    material = N.NiMaterialProperty()
    material.diffuse_color.r = material.diffuse_color.g = material.diffuse_color.b = 1
    material.ambient_color.r = material.ambient_color.g = material.ambient_color.b = 1
    material.alpha = 1
    if night:
        shader = N.BSShaderNoLightingProperty()
        donor = next(p for p in source if isinstance(p, N.BSShaderNoLightingProperty))
        for field in ('smooth', 'shader_type', 'environment_map_scale', 'texture_clamp_mode',
                      'falloff_start_angle', 'falloff_stop_angle', 'falloff_start_opacity', 'falloff_stop_opacity'):
            setattr(shader, field, getattr(donor, field))
        shader.shader_flags.deepcopy(donor.shader_flags)
        shader.shader_flags_2.deepcopy(donor.shader_flags_2)
        shader.shader_flags.sf_vertex_alpha = 0
        shader.shader_flags.sf_alpha_texture = 0
        shader.shader_flags_2.sf_2_z_buffer_write = 1
        shader.file_name = ('textures\\drivables\\smallplane\\'+filename+'.dds').encode()
        shader.falloff_start_angle = shader.falloff_start_opacity = 1
        material.emissive_color.r = material.emissive_color.g = material.emissive_color.b = 1
    else:
        shader = private_shader(next(p for p in source if isinstance(p, N.BSShaderPPLightingProperty)))
        ts = shader.texture_set = N.BSShaderTextureSet()
        ts.num_textures = 6
        ts.textures.update_size()
        ts.textures[0] = ('textures\\drivables\\smallplane\\'+filename+'.dds').encode()
        ts.textures[1] = b'textures\\drivables\\smallplane\\flat_n.dds'
    return [material, shader]


def face(name, radius, props):
    points = [(0, 0, 0)] + [(0, -radius*math.sin(n*math.tau/64), radius*math.cos(n*math.tau/64)) for n in range(64)]
    result = geometry(name, points, [(0, 1+(n+1)%64, 1+n) for n in range(64)], props)
    for uv, (_, y, z) in zip(result.data.uv_sets[0], points):
        uv.u, uv.v = .5-y/(2*radius), .5-z/(2*radius)
    result.update_tangent_space()
    return result


def install(root):
    textures()
    body = find(root, 'Body')
    source = list(find(body, 'PlanePanel').properties)
    shaders = source + [next(p for p in find(root, 'HeadlightConeL').properties if isinstance(p, N.BSShaderNoLightingProperty))]
    panel = make_node('PlaneInstruments', (195, 0, 165))
    angle = .35
    panel.rotation.m_11 = panel.rotation.m_33 = math.cos(angle)
    panel.rotation.m_13 = -math.sin(angle)
    panel.rotation.m_31 = math.sin(angle)
    body.add_child(panel)
    panel.add_child(box('PlaneInstrumentHousing', (1.5, 0, 0), (1.5, 30, 7.4), source))
    day = make_node('PlaneCockpitDay', (0, 0, 0))
    night = make_node('PlaneCockpitNight', (0, 0, 0))
    night.flags |= 1
    panel.add_child(day);panel.add_child(night)
    for index, (name, _, _, _) in enumerate(DIALS):
        y = 22.5 - index*15
        for lit, parent in ((False, day), (True, night)):
            obj = face('PlaneFace'+name+('Lit' if lit else ''), 6.7,
                       properties(shaders, name.lower()+('_lit' if lit else ''), lit))
            obj.translation.x = -.08
            obj.translation.y = y
            parent.add_child(obj)
        pivot = make_node('PlaneDial'+name, (-.20, y, 0))
        panel.add_child(pivot)
        for lit in (False, True):
            needle = geometry('PlaneNeedle'+('Night' if lit else 'Day')+name,
                              [(0, -.20, -.8), (0, -.09, 4.6), (0, .09, 4.6), (0, .20, -.8)],
                              [(0, 1, 2), (0, 2, 3)], properties(shaders, 'needle', lit))
            if lit: needle.flags |= 1
            pivot.add_child(needle)
        cap = face('PlaneDialHub'+name, .45, properties(source, 'needle', False))
        cap.translation.x = -.04
        pivot.add_child(cap)
    return {'dials': [d[0] for d in DIALS], 'night_lighting': 'existing lights switch',
            'height_datum': 'above ground', 'mount': [195, 0, 165]}
