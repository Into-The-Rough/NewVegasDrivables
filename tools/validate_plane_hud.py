"""Validate the HUD prefab and render actual policy output using its tile layout."""
import copy
import json
import math
import re
import xml.etree.ElementTree as ET
from PIL import Image, ImageDraw, ImageFont
from build_plane_hud import ROOT, XML, TEX, OUT, W, H, FONT


def tables():
    source=(ROOT/'drivables/DashboardRuntime.cpp').read_text()
    adapter=source.split('namespace PlaneDashboard',1)[1].split('namespace VertibirdDashboard',1)[0]
    def names(table):
        return re.findall(r'"([^"]+)"',re.search(rf'{table}\[\]=\{{(.*?)\}};',adapter,re.S)[1])
    return names('texts'),names('values')


def evaluate(node, parent, screen=(1280,720)):
    if node is None: return 0
    if not len(node): return float(node.text or 0)
    value=0
    for op in node:
        if 'src' in op.attrib:
            if op.get('src')=='parent()': arg=evaluate(parent.find(op.get('trait')),parent,screen)
            elif op.get('src')=='screen()': arg=screen[0 if op.get('trait')=='width' else 1]
            else: raise AssertionError(('unsupported source',op.attrib))
        else: arg=evaluate(op,parent,screen)
        if op.tag=='copy': value=arg
        elif op.tag=='add': value+=arg
        elif op.tag=='sub': value-=arg
        elif op.tag=='mul': value*=arg
        elif op.tag=='div': value/=arg
        elif op.tag=='eq': value=float(value==arg)
        else: raise AssertionError(('unsupported operator',op.tag))
    assert math.isfinite(value)
    return value


def state_root(root,state,names=None,prefix='plane'):
    root=copy.deepcopy(root)
    texts,values=names or tables()
    for name,value in zip(texts,state['text']): root.find(f"*[@name='{name}']/string").text=value
    for name,value in zip(values,state['value']): root.find(name).text=str(value)
    for field in ('speed','height'):
        for i,char in enumerate(state[field]):
            glyph={' ':'blank','-':'dash'}.get(char,char)
            root.find(f"image[@name='{prefix}{field.title()}{i}']/filename").text=f'drivables\\interface\\plane\\digit_{glyph}.dds'
    return root


def render(root):
    W,H=(round(evaluate(root.find(size),root)) for size in ('width','height'))
    image=Image.new('RGBA',(W,H),(0,0,0,0))
    for tile in sorted((n for n in root if n.tag in ('image','text')),key=lambda n:evaluate(n.find('depth'),root)):
        if not evaluate(tile.find('visible'),root): continue
        x,y=(evaluate(tile.find(axis),root) for axis in ('x','y'))
        color=tuple(round(evaluate(tile.find(c),root)) for c in ('red','green','blue','alpha'))
        if tile.tag=='image':
            w,h=(round(evaluate(tile.find(size),root)) for size in ('width','height'))
            if w<=0 or h<=0: continue
            path=ROOT/'mod/textures'/tile.findtext('filename').replace('\\','/')
            src=Image.open(path).convert('RGBA').resize((w,h),Image.Resampling.LANCZOS)
            src=Image.merge('RGBA',tuple(channel.point(lambda v,c=c:round(v*color[c]/255)) for c,channel in enumerate(src.split())))
            if tile.find('rotateangle') is not None:
                src=src.rotate(math.degrees(evaluate(tile.find('rotateangle'),root)),Image.Resampling.BICUBIC,expand=True)
                x+=(w-src.width)/2;y+=(h-src.height)/2
            image.alpha_composite(src,(round(x),round(y)))
        else:
            text=tile.findtext('string') or ''
            #native font 3 varies with any font replacement; this is a layout preview
            face=ImageFont.truetype(FONT,18)
            assert x+face.getlength(text)<W-8,(tile.get('name'),text,'text spills out of panel')
            ImageDraw.Draw(image).text((round(x),round(y)),text,font=face,fill=color,anchor='lt')
    return image


def main():
    root=ET.parse(XML).getroot()
    assert root.get('name')=='vehPlaneHUD' and root.findtext('visible')=='0' and root.findtext('locus')=='1'
    children={n.get('name'):n for n in root if n.get('name')}
    assert len(children)==len([n for n in root if n.get('name')])
    texts,values=tables()
    assert len(texts)==10 and len(values)==19
    for name in texts: assert children[name].tag=='text'
    for name in values: assert root.find(name) is not None
    for tile in children.values():
        if tile.tag=='image':
            path=ROOT/'mod/textures'/tile.findtext('filename').replace('\\','/')
            with Image.open(path) as im: assert im.format=='DDS' and im.mode=='RGBA'
            assert tile.findtext('zoom')=='-1'
    for screen in [(1024,768),(1280,720),(1280,960),(1920,1080),(2560,1080)]:
        x,y=evaluate(root.find('x'),root,screen),evaluate(root.find('y'),root,screen)
        assert x>=500 and y>=0 and x+W<=screen[0] and y+H<=screen[1]
        assert x>440,('overlaps reserved native compass area',screen)
    uio=(ROOT/'mod/uio/public/DrivablesPlaneHUD.txt').read_text().splitlines()
    assert uio==['Drivables\\DrivablesPlaneHUD.xml::hudmainmenu','true']
    source=''.join((ROOT/name).read_text() for name in ('drivables/DrivingHUD.cpp','drivables/DashboardRuntime.cpp'))
    assert 'DrivingCompass::active = KeepsNativeCompass(config);' in source
    assert 'return config.boat || config.fixedWing || IsVtolAircraft(config);' in source
    assert 'kDrivingHUDMask & ~HUDMainMenu::kHitPoints' in source
    assert 'PlaneDashboard::Hide(root);' in source and 'PlaneDashboard::Reset();' in source
    assert 'if (frame.config.fixedWing) {\n\t\t\tPlaneDashboard::Update(root,veh,dt,frame);' in source
    assert 'else if (bkg)' in source
    states=json.loads((OUT/'states.json').read_text())
    montage=Image.new('RGB',(W*2+48,(H+42)*3+16),(34,40,40))
    d=ImageDraw.Draw(montage)
    for index,state in enumerate(states):
        panel=render(state_root(root,state))
        panel.save(OUT/(state['name'].lower().replace(' ','_')+'.png'))
        x,y=16+(W+16)*(index%2),14+(H+42)*(index//2)
        d.text((x,y),'OFFLINE / '+state['name'].upper(),font=ImageFont.truetype(FONT,14),fill=(206,202,182))
        montage.paste(panel,(x,y+25),panel)
    montage.save(OUT/'hud_preview.png')
    print('PASS plane HUD: native tile contracts, alpha DDS, policy renders, lifecycle and compass clearance at five aspect/resolution sizes')


if __name__=='__main__':main()
