"""Build the plane HUD's native tiles and instrument art from one layout."""
import math
from pathlib import Path
import xml.etree.ElementTree as ET
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
TEX = ROOT / 'mod/textures/drivables/interface/plane'
XML = ROOT / 'mod/menus/prefabs/Drivables/DrivablesPlaneHUD.xml'
OUT = ROOT / 'build/plane_hud'
W, H, SS = 500, 272, 3
AMBER = (245, 193, 111, 255)
MUTED = (175, 166, 143, 255)
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'


def font(size):
    return ImageFont.truetype(FONT, size)


def save(image, name):
    image.save(TEX / (name + '.dds'))


def art():
    TEX.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    im = Image.new('RGBA', (W*SS, H*SS))
    d = ImageDraw.Draw(im)
    def box(bounds, fill, outline=None, radius=0):
        bounds = tuple(round(v*SS) for v in bounds)
        if radius: d.rounded_rectangle(bounds, radius*SS, fill, outline, width=SS)
        else: d.rectangle(bounds, fill, outline, width=SS)
    def line(points, color, width=1):
        d.line([(int(x*SS), int(y*SS)) for x, y in points], fill=color, width=width*SS)
    def label(x, y, text, size=10, color=MUTED, anchor='lt'):
        d.text((x*SS, y*SS), text, font=font(size*SS), fill=color, anchor=anchor)
    def circle(x, y, r, fill, outline=None):
        d.ellipse(((x-r)*SS, (y-r)*SS, (x+r)*SS, (y+r)*SS), fill, outline, width=SS)
    box((0, 0, W-1, H-1), (19, 25, 25, 204), (112, 103, 78, 225), 12)
    box((3, 3, W-4, H-4), None, (46, 52, 48, 210), 10)
    box((8, 8, 492, 59), (25, 32, 31, 223), radius=6)
    line([(16, 62), (484, 62)], (114, 101, 71, 210))
    box((13, 78, 139, 164), (6, 13, 15, 215), (62, 70, 64, 245), 6)
    box((345, 78, 487, 164), (6, 13, 15, 215), (62, 70, 64, 245), 6)
    label(27, 68, 'AIRSPEED', 10, AMBER)
    label(354, 68, 'GROUND HEIGHT / m', 10, AMBER)
    circle(247, 119, 55, (69, 71, 61, 250), (151, 134, 92, 255))
    circle(247, 119, 52, (9, 16, 18, 242), (31, 41, 41, 255))
    circle(247, 119, 45, (19, 36, 40, 218), (71, 89, 86, 250))
    for degrees in range(-60, 61, 15):
        angle = math.radians(degrees)
        line([(247+math.sin(angle)*r, 119-math.cos(angle)*r) for r in (47, 51)], MUTED)
    for dy in (-24, -12, 12, 24):
        line([(241, 119+dy), (253, 119+dy)], (66, 93, 94, 225))
    label(247, 88, 'ENGINES', 9, AMBER, 'mt')
    label(247, 179, 'WINGS / NOSE', 9, MUTED, 'mt')
    line([(16, 191), (484, 191)], (90, 89, 73, 230))
    for x, title in ((18, 'LANDING GEAR'), (137, 'POWER'), (261, 'FUEL'), (382, 'AIRFRAME')):
        label(x, 198, title, 9)
    for x in (137, 261, 382):
        box((x, 234, x+90, 237), (5, 12, 13, 235))
    box((9, 240, 491, 265), (8, 15, 16, 220), radius=4)
    for x, y in ((7, 69), (492, 69), (7, 233), (492, 233)):
        circle(x, y, 2, (128, 121, 101, 210))
        line([(x-1, y-1), (x+1, y+1)], (27, 33, 30, 230))
    im = im.resize((W, H), Image.Resampling.LANCZOS)
    save(im, 'panel')
    for char in '0123456789- ':
        glyph = Image.new('RGBA', (24*SS, 40*SS))
        ImageDraw.Draw(glyph).text((12*SS, 20*SS), char, font=font(36*SS), fill=AMBER, anchor='mm')
        save(glyph.resize((24, 40), Image.Resampling.LANCZOS), 'digit_'+{'-':'dash',' ':'blank'}.get(char,char))
    save(Image.new('RGBA',(1,1),(255,255,255,255)), 'solid')
    wings = Image.new('RGBA', (60*SS, 16*SS))
    wd = ImageDraw.Draw(wings)
    wd.line([(0, 5*SS), (21*SS, 5*SS), (21*SS, 9*SS)], fill=AMBER, width=2*SS)
    wd.line([(60*SS, 5*SS), (39*SS, 5*SS), (39*SS, 9*SS)], fill=AMBER, width=2*SS)
    wd.ellipse((27*SS, 2*SS, 33*SS, 8*SS), fill=AMBER)
    save(wings.resize((60,16),Image.Resampling.LANCZOS), 'wings')
    lamp=Image.new('RGBA',(10*SS,10*SS))
    ImageDraw.Draw(lamp).ellipse((SS,SS,9*SS,9*SS), fill=(255,255,255,255))
    save(lamp.resize((10,10),Image.Resampling.LANCZOS),'lamp')


def tag(node, name, value):
    child=ET.SubElement(node,name)
    if isinstance(value,str) and value.startswith('<'):
        source=ET.fromstring('<value>'+value+'</value>')
        child.extend(list(source))
    else: child.text=str(value)
    return child


def parent(trait):
    return f'<copy src="parent()" trait="{trait}"/>'


def tile(root, kind, name, x, y, w=None, h=None, depth=12, visible='1', color=AMBER):
    obj=ET.SubElement(root,kind,{'name':name})
    for key,value in [('visible',visible),('x',x),('y',y),('depth',depth)]: tag(obj,key,value)
    if w is not None: tag(obj,'width',w)
    if h is not None: tag(obj,'height',h)
    for key,value in zip(('red','green','blue'),color): tag(obj,key,value)
    tag(obj,'alpha',255);tag(obj,'systemcolor',0)
    return obj


def texture(obj, name):
    tag(obj,'filename','drivables\\interface\\plane\\'+name+'.dds')
    tag(obj,'zoom',-1)


def text(root,name,x,y,value='',color=AMBER,visible='1'):
    obj=tile(root,'text',name,x,y,visible=visible,color=color)
    tag(obj,'font',3);tag(obj,'justify',0);tag(obj,'string',value or ' ')
    return obj


def prefab():
    root=ET.Element('rect',{'name':'vehPlaneHUD'})
    for key,value in [('visible',0),('locus',1),('width',W),('height',H),('depth',15),
                      ('x',f'<copy src="screen()" trait="width"/><sub>{W+24}</sub>'),
                      ('y',f'<copy src="screen()" trait="height"/><sub>{H+24}</sub>')]:tag(root,key,value)
    for key,value in [('_bank',0),('_horizonX',0),('_horizonY',0),('_horizonWidth',86),
                      ('_power',0),('_fuel',0),('_hull',0),('_cruise',0),('_gearDown',0),('_gearMoving',0),
                      ('_cueR',190),('_cueG',181),('_cueB',157),('_engine0',0),('_engine1',0),
                      ('_engine2',0),('_engine3',0),('_engineCount',2),('_valid',0)]:tag(root,key,value)
    texture(tile(root,'image','planePanel',0,0,W,H,depth=0,color=(255,255,255)),'panel')
    text(root,'planeMode',18,10)
    text(root,'planeTarget',18,34,color=MUTED)
    text(root,'planeCruiseOff',353,10,'MANUAL',MUTED,parent('_cruise')+'<eq>0</eq>')
    text(root,'planeCruiseOn',333,10,'CRUISE HOLD',(137,211,153),parent('_cruise'))
    for group,count,x in [('Speed',3,38),('Height',4,368)]:
        for i in range(count): texture(tile(root,'image',f'plane{group}{i}',x+i*24,92,24,40,color=(255,255,255)),'digit_dash')
    text(root,'planeUnits',54,138,'KT',MUTED)
    text(root,'planeClimb',359,138,'---',MUTED)
    horizon=tile(root,'image','planeHorizon',parent('_horizonX')+'<add>247</add><sub>'+parent('_horizonWidth')+'<div>2</div></sub>',
                 parent('_horizonY')+'<add>118</add>',parent('_horizonWidth'),2,visible=parent('_valid'),color=(217,230,212))
    texture(horizon,'solid');tag(horizon,'rotateaxisx',parent('_horizonWidth')+'<div>2</div>')
    tag(horizon,'rotateaxisy',1);tag(horizon,'rotateangle',parent('_bank'))
    texture(tile(root,'image','planeWings',217,114,60,16,depth=14,color=(255,255,255)),'wings')
    #the outer pair only appears on a four-engine aircraft, so a twin reads as two centred bars
    for index,x in enumerate((146,170,316,340)):
        shown='1' if 1<=index<=2 else parent('_engineCount')+'<eq>4</eq>'
        well=tile(root,'image','planeEngineWell'+str(index),x-2,101,8,49,depth=13,
                  visible=shown,color=(24,30,29))
        texture(well,'solid')
        obj=tile(root,'image','planeEngine'+str(index),x,parent('_engine'+str(index))+'<mul>-41</mul><add>146</add>',4,
                 parent('_engine'+str(index))+'<mul>41</mul>',visible=shown,color=(137,211,153))
        texture(obj,'solid')
    for index in range(3):
        obj=tile(root,'image','planeGearLamp'+str(index),18+index*14,216,10,10,
                 color=(parent('_gearMoving')+'<mul>118</mul><add>137</add>',
                        parent('_gearMoving')+'<mul>-15</mul><add>211</add>',
                        parent('_gearMoving')+'<mul>-57</mul><add>153</add>'))
        obj.find('alpha').clear();obj.find('alpha').extend(list(ET.fromstring('<value>'+parent('_gearDown')+'<add>'+parent('_gearMoving')+'</add><mul>195</mul><add>60</add></value>')))
        texture(obj,'lamp')
    for name,x in [('Gear',65),('Power',137),('Fuel',261),('Hull',382)]:text(root,'plane'+name,x,211)
    for name,x,color in [('power',137,AMBER),('fuel',261,(137,211,153)),('hull',382,(185,196,179))]:
        obj=tile(root,'image','planeBar'+name.title(),x,234,parent('_'+name)+'<mul>90</mul>',3,color=color)
        texture(obj,'solid')
    text(root,'planeCue',18,241,color=(parent('_cueR'),parent('_cueG'),parent('_cueB')))
    text(root,'planePayload',18,168)
    ET.indent(root,space='  ')
    XML.parent.mkdir(parents=True,exist_ok=True)
    XML.write_text(ET.tostring(root,encoding='unicode')+'\n')
    (ROOT/'mod/uio/public/DrivablesPlaneHUD.txt').write_text('Drivables\\DrivablesPlaneHUD.xml::hudmainmenu\ntrue\n')


def flight_path():
    """the flight path marker: a ring with wings and a fin, tinted by its tile, placed each frame by code"""
    S=48
    im=Image.new('RGBA',(S*SS,S*SS))
    d=ImageDraw.Draw(im)
    c,r,w=S*SS/2,7*SS,2*SS
    white=(255,255,255,255)
    d.ellipse((c-r,c-r,c+r,c+r),outline=white,width=w)
    d.line([(c-r-12*SS,c),(c-r,c)],fill=white,width=w)
    d.line([(c+r,c),(c+r+12*SS,c)],fill=white,width=w)
    d.line([(c,c-r),(c,c-r-7*SS)],fill=white,width=w)
    TEX.mkdir(parents=True,exist_ok=True)
    save(im.resize((S,S),Image.Resampling.LANCZOS),'flight_path')
    root=ET.Element('rect',{'name':'vehFlightPath'})
    for key,value in [('visible',0),('locus',1),('depth',14),('x',0),('y',0),('width',S),('height',S)]:tag(root,key,value)
    texture(tile(root,'image','flightPathSymbol',0,0,S,S,depth=0,color=(137,211,153)),'flight_path')
    ET.indent(root,space='  ')
    (XML.parent/'DrivablesFlightPath.xml').write_text(ET.tostring(root,encoding='unicode')+'\n')
    (ROOT/'mod/uio/public/DrivablesFlightPath.txt').write_text('Drivables\\DrivablesFlightPath.xml::hudmainmenu\ntrue\n')


def course_marker():
    """the next hoop or pylon of a running course: a heavy ring round a dot, its label beside it"""
    S=40
    im=Image.new('RGBA',(S*SS,S*SS))
    d=ImageDraw.Draw(im)
    c,r=S*SS/2,13*SS
    white=(255,255,255,255)
    d.ellipse((c-r,c-r,c+r,c+r),outline=white,width=4*SS)
    d.ellipse((c-3*SS,c-3*SS,c+3*SS,c+3*SS),fill=white)
    TEX.mkdir(parents=True,exist_ok=True)
    save(im.resize((S,S),Image.Resampling.LANCZOS),'course_marker')
    gold=(255,214,92)
    root=ET.Element('rect',{'name':'vehCourseMarker'})
    for key,value in [('visible',0),('locus',1),('depth',14),('x',0),('y',0),('width',S),('height',S)]:tag(root,key,value)
    texture(tile(root,'image','courseMarkerSymbol',0,0,S,S,depth=0,color=gold),'course_marker')
    text(root,'courseMarkerText',S+4,S//2-12,color=gold)
    ET.indent(root,space='  ')
    (XML.parent/'DrivablesCourseMarker.xml').write_text(ET.tostring(root,encoding='unicode')+'\n')
    (ROOT/'mod/uio/public/DrivablesCourseMarker.txt').write_text('Drivables\\DrivablesCourseMarker.xml::hudmainmenu\ntrue\n')


if __name__=='__main__':
    art();prefab();flight_path();course_marker()
    print('built plane HUD art and native prefab')
