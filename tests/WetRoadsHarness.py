"""Wet roads and wheel spray: every twin the plugin names is shipped as a loadable texture, the swap follows the engine's own recipe."""
from pathlib import Path
import re
import struct
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'drivables/WetRoads.cpp').read_text()
flat=re.sub(r'\s+','',source)
def header(path):
 d=path.read_bytes()[:128];assert d[:4]==b'DDS ',path
 height,width=struct.unpack('<2I',d[12:20]);mips=struct.unpack('<I',d[28:32])[0]
 return width,height,mips,d[84:88]
rows=re.findall(r'\{"([^"]+)",\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]+)"\}',source)
assert len(rows)>=2,rows
for dry,dry_n,wet,wet_n in rows:
 for name in (wet,wet_n):
  path=ROOT/'mod/textures'/name.replace('\\\\','/')
  assert path.is_file(),path
  width,height,mips,fourcc=header(path)
  #a power of two with the whole chain down to 1x1, the default loader refuses a short one
  assert width==height and width&(width-1)==0 and mips==width.bit_length(),(path,width,height,mips)
  assert fourcc==(b'DXT5' if name.endswith('_n.dds') else b'DXT1'),(path,fourcc)
 assert wet.startswith('drivables\\\\wet\\\\') and wet_n.startswith('drivables\\\\wet\\\\')
 #a twin stands in for a texture of the same size
 own=ROOT/'mod/textures'/dry.replace('\\\\','/')
 if own.is_file():assert header(own)[:2]==header(ROOT/'mod/textures'/wet.replace('\\\\','/'))[:2],dry
#the engine's own set builder 0x592D20: a fresh set, paths under Data\Textures through vtable +0x94, installed at +0xA4, textures reread
assert 'BSShaderTextureSet::Create()' in flat and '(*(UInt32**)fresh)[37]' in flat
assert flat.index('ThisCall<void>(0x48B2F0,shader,fresh);')<flat.index('ThisCall<void>(0xB66AD0,shader,0,0);')
assert 'sprintf_s(path,"Data\\\\Textures\\\\%s",swapped);' in flat
#the old set is read before it is replaced, and both slots must match before a shape turns over
assert flat.index('old->textures[slot].m_data')<flat.index('ThisCall<void>(0x48B2F0')
assert 'if(_stricmp(diffuse,from)||_stricmp(normal,fromNormal))continue;' in flat
#a set of another class is never read by this one's layout, and the reread is only run on a property with all six slots
assert 'kVtbl_BSShaderTextureSet=0x102C04C;' in flat
assert flat.index('*(UInt32*)shader->textureSet!=kVtbl_BSShaderTextureSet)return0;')<flat.index('Tail(shader->textureSet->textures[0].m_data)')
assert flat.index('for(NiTexture**slot:shader->srcTextures)if(!slot)returnfalse;')<flat.index('BSShaderTextureSet::Create()')
#shapes are touched after the cell locks are released, found again by id
scan=flat[flat.index('staticvoidScan()'):]
assert scan.index('Collect(cell,visits);')<scan.index('LookupForm(s_ids[i])')
assert 'cell->RefLockEnter();' in flat and 'cell->RefLockLeave();' in flat and 'Walk(' not in flat[flat.index('staticvoidCollect('):flat.index('staticconstchar*Tail(')]
wet_at=float(re.search(r'kWetAt = ([0-9.]+)f',source).group(1));dry_at=float(re.search(r'kDryAt = ([0-9.]+)f',source).group(1))
assert 0<dry_at<wet_at<1
assert 'if(!s_everWet||s_busy||!(dt>0))return;' in flat
spray=(ROOT/'drivables/WheelSpray.cpp').read_text()
asset=re.search(r'kSpray = "([^"]+)"',spray).group(1).replace('\\\\','/')
assert (ROOT/'mod/meshes'/asset).is_file(),asset
core=re.sub(r'\s+','',(ROOT/'Drivables.cpp').read_text())
assert 'if(tyreContact&&RoadWetness::g_amount>0){' in core and 'WheelSpray::Update(veh,sprayWheels,c.bicycle?1:2,s_fAlpha,s_dynamics.forward,dt);' in core
assert 's_cur->springs.fGndZ[2],s_cur->springs.fWheelSupport[2]' in core
print('PASS wet twins ship with full mip chains, the swap follows the engine set builder, spray rides the rear wheels')
