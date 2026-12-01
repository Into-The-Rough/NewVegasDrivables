"""Keep paired curve grips in the straight pose's supported saddle frame."""
import bpy

from horse_riding_posture_study import _apply_arm_ik_targets


def elbow_targets(rider):
    bones=rider.pose.bones
    lateral=(bones['Bip01 UpperArm.R'].head-bones['Bip01 UpperArm.L'].head).normalized()
    up=(bones['Bip01 Spine2'].head-bones['Bip01 Pelvis'].head).normalized()
    forward=up.cross(lateral).normalized()
    return {side:bones['Bip01 UpperArm.'+side].head+10*(-forward+lateral*(.25 if side=='R' else -.25))
            for side in ('L','R')}


def capture(rider,saddle):
    inverse=saddle.inverted()
    return {side:{part:inverse@rider.matrix_world@rider.pose.bones['Bip01 '+part+'.'+side].matrix
                  for part in ('Hand','Forearm')} for side in ('L','R')}


def fit(rider,saddle,reference):
    inverse=rider.matrix_world.inverted()
    wrists,elbows={},elbow_targets(rider)
    adjustment=0
    for side in ('L','R'):
        target=inverse@saddle@reference[side]['Hand']
        hand=rider.pose.bones['Bip01 Hand.'+side]
        rotation=target.to_3x3().to_4x4()
        rotation.translation=hand.matrix.translation
        hand.matrix=rotation
        shoulder=rider.pose.bones['Bip01 UpperArm.'+side].head
        elbow=rider.pose.bones['Bip01 Forearm.'+side].head
        reach=((elbow-shoulder).length+(hand.head-elbow).length)*.92
        delta=target.translation-shoulder
        adjustment=max(adjustment,max(0,delta.length-reach))
        wrists[side]=shoulder+delta.normalized()*min(delta.length,reach)
    bpy.context.view_layer.update()
    _apply_arm_ik_targets(rider,set(rider.pose.bones.keys()),wrists,elbows)
    error=max((rider.pose.bones['Bip01 Hand.'+side].head-wrists[side]).length for side in wrists)
    return error,adjustment
