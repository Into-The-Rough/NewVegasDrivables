"""Stable native-channel imports for the motion fitting pipeline."""
import hashlib
from pathlib import Path

import bpy
from mathutils import Matrix
import render_hap_horse_rider_composite as composite

ROOT = Path(__file__).resolve().parents[1]
_import_kf = composite.import_kf
_sample_basis = composite.sample_basis


def import_kf(actor,path,sample_fps=None):
    expanded = ROOT/'build/horse-motion-implementation/imports'/(hashlib.sha256(Path(path).read_bytes()).hexdigest()+'.kf')
    if not expanded.exists():
        raise FileNotFoundError(f'run expand_horse_motion_imports.py for {path}')
    actor.animation_data.action = None
    for bone in actor.pose.bones:
        bone.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()
    #the tight sprint-right arm path needs 960 hz; niftools rounds colliding keys
    return _import_kf(actor,str(expanded),max(sample_fps or 30,960))


def sample_basis(actor,action,frame):
    actor.animation_data.action = None
    for bone in actor.pose.bones:
        bone.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()
    return _sample_basis(actor,action,frame)


def install():
    composite.import_kf = import_kf
    composite.sample_basis = sample_basis
