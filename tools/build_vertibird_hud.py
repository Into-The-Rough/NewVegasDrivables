"""Build the Vertibird's hover instruments using the aircraft HUD's native art conventions."""
import math
import xml.etree.ElementTree as ET
from PIL import Image, ImageDraw
from build_plane_hud import ROOT, SS, AMBER, MUTED, font, tag, tile, parent, text, texture

W,H=500,302
TEX=ROOT/'mod/textures/drivables/interface/vertibird'
XML=ROOT/'mod/menus/prefabs/Drivables/DrivablesVertibirdHUD.xml'
OUT=ROOT/'build/vertibird_hud'


def art():
    TEX.mkdir(parents=True,exist_ok=True);OUT.mkdir(parents=True,exist_ok=True)
    im=Image.new('RGBA',(W*SS,H*SS));d=ImageDraw.Draw(im)
    def box(bounds,fill,outline=None,radius=0):
        bounds=tuple(round(v*SS) for v in bounds)
        if radius:d.rounded_rectangle(bounds,radius*SS,fill,outline,width=SS)
        else:d.rectangle(bounds,fill,outline,width=SS)
    def line(points,color,width=1):
        d.line([(int(x*SS),int(y*SS)) for x,y in points],fill=color,width=width*SS)
    def label(x,y,value,size=10,color=MUTED,anchor='lt'):
        d.text((x*SS,y*SS),value,font=font(size*SS),fill=color,anchor=anchor)
    def circle(x,y,r,fill,outline=None):
        d.ellipse(((x-r)*SS,(y-r)*SS,(x+r)*SS,(y+r)*SS),fill,outline,width=SS)
    box((0,0,W-1,H-1),(19,25,25,204),(112,103,78,225),12)
    box((3,3,W-4,H-4),None,(46,52,48,210),10)
    box((8,8,492,59),(25,32,31,223),radius=6)
    line([(16,62),(484,62)],(114,101,71,210))
    box((13,78,139,164),(6,13,15,215),(62,70,64,245),6)
    box((345,78,487,164),(6,13,15,215),(62,70,64,245),6)
    label(27,68,'HORIZONTAL SPEED',10,AMBER)
    label(354,68,'GROUND HEIGHT / m',10,AMBER)
    circle(247,119,55,(69,71,61,250),(151,134,92,255))
    circle(247,119,52,(9,16,18,242),(31,41,41,255))
    circle(247,119,45,(19,36,40,218),(71,89,86,250))
    for r in (21,43):circle(247,119,r,None,(63,89,84,225))
    line([(204,119),(290,119)],(63,89,84,225))
    line([(247,76),(247,162)],(63,89,84,225))
    for degrees in range(0,360,45):
        angle=math.radians(degrees)
        line([(247+math.sin(angle)*r,119-math.cos(angle)*r) for r in (47,51)],MUTED)
    line([(241,91),(247,84),(253,91)],AMBER)
    label(247,179,'HOVER DRIFT / 5 KT',9,MUTED,'mt')
    line([(16,191),(484,191)],(90,89,73,230))
    for x,title in ((137,'ROTOR SPEED'),(261,'FUEL'),(382,'AIRFRAME')):
        label(x,198,title,9)
        box((x,234,x+90,237),(5,12,13,235))
    line([(16,242),(484,242)],(62,70,64,210))
    box((9,272,491,295),(8,15,16,220),radius=4)
    for x,y in ((7,69),(492,69),(7,265),(492,265)):
        circle(x,y,2,(128,121,101,210))
        line([(x-1,y-1),(x+1,y+1)],(27,33,30,230))
    im.resize((W,H),Image.Resampling.LANCZOS).save(TEX/'panel.dds')
    dot=Image.new('RGBA',(12*SS,12*SS));dd=ImageDraw.Draw(dot)
    dd.ellipse((SS,SS,11*SS,11*SS),fill=(137,211,153,255),outline=(218,240,205,255),width=SS)
    dot.resize((12,12),Image.Resampling.LANCZOS).save(TEX/'drift.dds')


def prefab():
    root=ET.Element('rect',{'name':'vehVertibirdHUD'})
    for key,value in [('visible',0),('locus',1),('width',W),('height',H),('depth',15),
                      ('x',f'<copy src="screen()" trait="width"/><sub>{W+24}</sub>'),
                      ('y',f'<copy src="screen()" trait="height"/><sub>{H+24}</sub>')]:tag(root,key,value)
    for key,value in [('_driftX',0),('_driftY',0),('_rotor',0),('_fuel',0),('_hull',0),('_hold',0),
                      ('_gearDown',0),('_gearMoving',0),('_cueR',190),('_cueG',181),('_cueB',157),('_valid',0)]:tag(root,key,value)
    panel=tile(root,'image','birdPanel',0,0,W,H,depth=0,color=(255,255,255))
    tag(panel,'filename','drivables\\interface\\vertibird\\panel.dds');tag(panel,'zoom',-1)
    text(root,'birdMode',18,10)
    text(root,'birdTarget',18,34,color=MUTED)
    text(root,'birdStatus',348,10,color=(parent('_hold')+'<mul>-53</mul><add>190</add>',
        parent('_hold')+'<mul>30</mul><add>181</add>',parent('_hold')+'<mul>-4</mul><add>157</add>'))
    for group,count,x in [('Speed',3,38),('Height',4,368)]:
        for i in range(count):texture(tile(root,'image',f'bird{group}{i}',x+i*24,92,24,40,color=(255,255,255)),'digit_dash')
    text(root,'birdUnits',54,138,'KT',MUTED)
    text(root,'birdClimb',359,138,'---',MUTED)
    dot=tile(root,'image','birdDrift',parent('_driftX')+'<add>241</add>',parent('_driftY')+'<add>113</add>',12,12,
        visible=parent('_valid'),color=(255,255,255))
    tag(dot,'filename','drivables\\interface\\vertibird\\drift.dds');tag(dot,'zoom',-1)
    #gear mode replaces the static label so the existing manual override stays visible
    text(root,'birdGearMode',18,194,color=MUTED)
    for index in range(4):
        obj=tile(root,'image','birdGearLamp'+str(index),18+index*11,218,10,10,
            color=(parent('_gearMoving')+'<mul>118</mul><add>137</add>',
                   parent('_gearMoving')+'<mul>-15</mul><add>211</add>',
                   parent('_gearMoving')+'<mul>-57</mul><add>153</add>'))
        obj.remove(obj.find('alpha'))
        tag(obj,'alpha',parent('_gearDown')+'<add>'+parent('_gearMoving')+'</add><mul>195</mul><add>60</add>')
        texture(obj,'lamp')
    for name,x in [('Gear',65),('Rotor',137),('Fuel',261),('Hull',382)]:text(root,'bird'+name,x,213)
    for name,x,color in [('rotor',137,AMBER),('fuel',261,(137,211,153)),('hull',382,(185,196,179))]:
        texture(tile(root,'image','birdBar'+name.title(),x,234,parent('_'+name)+'<mul>90</mul>',3,color=color),'solid')
    text(root,'birdPayload',18,248)
    text(root,'birdImpact',193,248,color=MUTED)
    text(root,'birdThermal',359,248,color=MUTED)
    text(root,'birdCue',18,273,color=(parent('_cueR'),parent('_cueG'),parent('_cueB')))
    ET.indent(root,space='  ')
    XML.write_text(ET.tostring(root,encoding='unicode')+'\n')
    (ROOT/'mod/uio/public/DrivablesVertibirdHUD.txt').write_text('Drivables\\DrivablesVertibirdHUD.xml::hudmainmenu\ntrue\n')


if __name__=='__main__':
    art();prefab()
    print('built Vertibird HUD art and native prefab')
