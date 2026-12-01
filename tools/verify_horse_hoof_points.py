import sys,json
from pathlib import Path
import bpy
from mathutils import Vector,Matrix
from bpy_extras.io_utils import axis_conversion
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from horse_riding_posture_study import evaluated_points
install();bpy.ops.wm.open_mainfile(filepath=str(ROOT/'build/horse-motion-implementation/reins/fitted.blend'))
horse=bpy.data.objects['Horse'];horse.matrix_world=Matrix.Identity(4)
axes=horse.data.nif_armature;c=axis_conversion(axes.axis_forward,axes.axis_up).to_4x4()
print('AXES',axes.axis_forward,axes.axis_up, list(map(list,c)))
points=json.loads((ROOT/'docs/horse-hoof-research/landmarks.json').read_text())
indices=json.loads((ROOT/'build/horse-motion-implementation/hoof-probe.json').read_text())['sole_vertices']
report={n:{'native':list(c.inverted()@Vector(v['blender_bone_local_point'])),'error':0} for n,v in points.items()}
for item in json.loads((ROOT/'docs/horse-hoof-research/inputs.json').read_text()):
 a=composite.import_kf(horse,str(ROOT/item['path']),sample_fps=960);start,end=composite.frame_range(a)
 for phase in (0,.2,.4,.6,.8):
  composite.apply_basis(horse,composite.sample_basis(horse,a,start+(end-start)*phase));p=evaluated_points(bpy.data.objects['Horse Body'])
  for n,v in report.items():
   sole=sum((p[i] for i in indices[n]),Vector())/len(indices[n]);native=horse.pose.bones[n].matrix@c@Vector(v['native']);v['error']=max(v['error'],(sole-native).length)
print(report);assert max(v['error'] for v in report.values())<.001
(ROOT/'build/hoof-native-points.json').write_text(json.dumps(report,indent=2))
