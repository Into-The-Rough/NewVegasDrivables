"""Validate and preview the Vertibird HUD using actual presentation-policy output."""
import json
import re
import xml.etree.ElementTree as ET
from PIL import Image, ImageDraw, ImageFont
from build_plane_hud import ROOT, FONT
from build_vertibird_hud import XML, OUT, W, H
from validate_plane_hud import evaluate, state_root, render


def main():
    root=ET.parse(XML).getroot()
    assert root.get('name')=='vehVertibirdHUD' and root.findtext('visible')=='0' and root.findtext('locus')=='1'
    source=(ROOT/'drivables/DashboardRuntime.cpp').read_text()
    adapter=source.split('namespace VertibirdDashboard',1)[1].split('\n\tvoid Reset()',1)[0]
    def names(table):return re.findall(r'"([^"]+)"',re.search(rf'{table}\[\]=\{{(.*?)\}};',adapter,re.S)[1])
    texts,values=names('texts'),names('values')
    children={n.get('name'):n for n in root if n.get('name')}
    assert len(children)==len([n for n in root if n.get('name')])
    assert len(texts)==13 and len(values)==12
    for name in texts:assert children[name].tag=='text'
    for name in values:assert root.find(name) is not None
    for tile in children.values():
        if tile.tag=='image':
            path=ROOT/'mod/textures'/tile.findtext('filename').replace('\\','/')
            with Image.open(path) as im:assert im.format=='DDS' and im.mode=='RGBA'
            assert tile.findtext('zoom')=='-1'
    for screen in [(1024,768),(1280,720),(1280,960),(1920,1080),(2560,1080)]:
        x,y=evaluate(root.find('x'),root,screen),evaluate(root.find('y'),root,screen)
        assert x>=500 and y>=0 and x+W<=screen[0] and y+H<=screen[1]
        assert x>440,('overlaps reserved native compass area',screen)
    assert (ROOT/'mod/uio/public/DrivablesVertibirdHUD.txt').read_text().splitlines()==[
        'Drivables\\DrivablesVertibirdHUD.xml::hudmainmenu','true']
    assert 'DrivingCompass::active = config.boat || config.fixedWing || UsesRotorcraftPresentation(config);' in (ROOT/'drivables/DrivingHUD.cpp').read_text()
    assert 'VertibirdDashboard::Hide(root);' in source and 'VertibirdDashboard::Reset();' in source
    branch=source.split('else if (UsesRotorcraftPresentation(frame.config)) {\n\t\t\tVertibirdDashboard::Update',1)[1].split('else if (bkg)',1)[0]
    assert 'vehReticle' in branch and 's_hudShown=true' in branch
    assert 'ProbeGround' not in adapter and 'snap.hasBody&&snap.proxyRefID==vehicle->refID' in adapter
    assert 'ShipWeapons::Telemetry' in adapter and 'OneBody::ReadGearStatus' in adapter
    states=json.loads((OUT/'states.json').read_text())
    montage=Image.new('RGB',(W*2+48,(H+42)*3+16),(34,40,40));d=ImageDraw.Draw(montage)
    for index,state in enumerate(states):
        panel=render(state_root(root,state,(texts,values),'bird'))
        panel.save(OUT/(state['name'].lower().replace(' ','_')+'.png'))
        x,y=16+(W+16)*(index%2),14+(H+42)*(index//2)
        d.text((x,y),'OFFLINE / '+state['name'].upper(),font=ImageFont.truetype(FONT,14),fill=(206,202,182))
        montage.paste(panel,(x,y+25),panel)
    montage.save(OUT/'hud_preview.png')
    print('PASS Vertibird HUD: native tile contracts, art, policy renders, lifecycle, weapons display and compass clearance')


if __name__=='__main__':main()
