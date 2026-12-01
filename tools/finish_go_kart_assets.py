"""Fit the kart's lamps and write eight paint variants from one rig."""
import io
import os
import sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable]+sys.argv, dict(os.environ,PYTHONHASHSEED='0'))
from pyffi.formats.nif import NifFormat
from build_vehicle_onebody import load, lamp_properties
from split_corvega_hood import make_node
from add_vehicle_headlights import fresh_donor
from make_go_kart_textures import COLOURS

ROOT = Path(__file__).resolve().parents[1]
MESH = ROOT / 'mod/meshes/drivables/go_kart'


def main():
    data = load(MESH / 'go_kart_onebody.nif'); root = data.roots[0]
    nodes = {b.name.decode(): b for b in root.tree() if hasattr(b,'name') and b.name}
    body = nodes['Body']
    assert 'HeadlightL' not in nodes, 'rebuild onebody before finishing'
    for side,y in [('L',24),('R',-24)]:
        source = nodes['Headlamp'+side]
        anchor = make_node('Headlight'+side,(73.85,y,15)); body.add_child(anchor)
        cone = fresh_donor(); cone.name = ('HeadlightCone'+side).encode(); cone.scale = .45
        anchor.add_child(cone)
        glow = next(b for b in load(MESH / 'go_kart_onebody.nif').roots[0].tree() if getattr(b, 'name', None) == source.name); glow.name = ('HeadlightGlow'+side).encode()
        glow.set_transform(source.get_transform(body) * anchor.get_transform(body).get_inverse())
        glow.translation.x += .08
        props = lamp_properties((1.0,.93,.72)); glow.num_properties=len(props);glow.properties.update_size()
        for i,p in enumerate(props):glow.properties[i]=p
        anchor.add_child(glow)
    for name,colour in [('BrakeLights',(1,.01,.002)),('ReverseLights',(1,.9,.72))]:
        group=make_node(name,(0,0,0));group.flags=15;body.add_child(group)
        for side in ('L','R'):
            source=nodes['Taillamp'+side];glow=next(b for b in load(MESH / 'go_kart_onebody.nif').roots[0].tree() if getattr(b, 'name', None) == source.name)
            glow.name=(name+side).encode();glow.translation.x-=.12 if name=='BrakeLights' else .14
            props=lamp_properties(colour);glow.num_properties=len(props);glow.properties.update_size()
            for i,p in enumerate(props):glow.properties[i]=p
            group.add_child(glow)
            dead=make_node('Dead'+name+side,(0,0,0));dead.flags=15;body.add_child(dead)
    for colour in COLOURS:
        stream=io.BytesIO();data.write(stream);stream.seek(0);variant=NifFormat.Data();variant.read(stream)
        for b in variant.get_global_iterator():
            if isinstance(b,NifFormat.BSShaderTextureSet):
                for i,t in enumerate(b.textures):
                    if b'kart_red_d.dds' in t:b.textures[i]=t.replace(b'kart_red_d.dds',('kart_'+colour+'_d.dds').encode())
        path=MESH/('go_kart_'+colour+'.nif')
        with path.open('wb') as f:variant.write(f)
    with (MESH/'go_kart_onebody.nif').open('wb') as f:data.write(f)
    print('eight kart variants with front beams and rear brake/reverse layers')


if __name__ == '__main__':main()
