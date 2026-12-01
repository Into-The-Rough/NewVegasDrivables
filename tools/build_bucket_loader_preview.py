#!/usr/bin/env python3
"""Render static rig previews without starting the game."""
import json
import os
import sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from mpl_toolkits.mplot3d.art3d import Poly3DCollection
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load,world_map,transform_point

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/bucket_loader'
PATH=ROOT/'mod/meshes/drivables/bucket_loader/bucket_loader_onebody.nif'


def collect(root,operator=False,collision=False):
    worlds=world_map(root);polys=[];colours=[]
    for shape in root.tree():
        if not isinstance(shape,N.NiTriShape):continue
        name=shape.name.decode()
        if operator and not (name.startswith(('Cabin','Seat','Control','Left','Right','ReactorGauge','BucketLoaderGlass'))):continue
        vertices=np.array([transform_point(worlds[id(shape)],v) for v in shape.data.vertices])
        triangles=np.array(shape.data.get_triangles());faces=vertices[triangles]
        if 'Glass' in name:base=np.array([.37,.66,.70]);alpha=.23
        elif name.startswith(('Trk','Tread','Grouser')):base=np.array([.31,.30,.26]);alpha=1
        elif name.startswith('Cable'):base=np.array([.17,.17,.15]);alpha=1
        elif name.startswith('Seat'):base=np.array([.17,.22,.18]);alpha=1
        else:base=np.array([.55,.48,.28]);alpha=1
        normal=np.cross(faces[:,1]-faces[:,0],faces[:,2]-faces[:,0]);normal/=np.maximum(np.linalg.norm(normal,axis=1)[:,None],1e-9)
        light=np.clip(normal@np.array([.4,-.5,.75]),0,1)*.55+.45
        col=np.concatenate([base[None,:]*light[:,None],np.full((len(faces),1),alpha)],axis=1)
        polys.extend(faces);colours.extend(col)
    return polys,colours


def main():
    fig=plt.figure(figsize=(18,7),facecolor='#eeeeea')
    data=load(PATH)
    for slot,(title,elev,azim,operator) in enumerate([
        ('Restored quarry shovel',21,-58,False),('Cabin and operator controls',24,-51,True)],1):
        ax=fig.add_subplot(1,2,slot,projection='3d');ax.set_facecolor('#eeeeea')
        polys,colours=collect(data.roots[0],operator)
        ax.add_collection3d(Poly3DCollection(polys,facecolors=colours,edgecolors='none',zsort='average'))
        points=np.concatenate(polys)
        low,high=points.min(0),points.max(0);center=(low+high)/2
        span=(high-low);radius=max(span)/2*1.05
        if operator:radius=115;center=np.array([80,-85,222])
        ax.set_xlim(center[0]-radius,center[0]+radius);ax.set_ylim(center[1]-radius,center[1]+radius)
        ax.set_zlim(center[2]-radius,center[2]+radius);ax.set_box_aspect((1,1,1));ax.view_init(elev,azim)
        ax.set_axis_off();ax.set_title(title,fontsize=15)
    fig.subplots_adjust(left=0,right=1,bottom=0,top=.95,wspace=0)
    fig.savefig(WORK/'preview.png',dpi=140)
    print('bucket loader preview written')


if __name__=='__main__':main()
