"""Map moved transition storage to existing harness doubles; keep production bodies."""
import re


def legacy_transition_schema(text):
    for field, old in [('phase', 'mountPhase'), ('timer', 'mountTimer'),
                       ('vehicleID', 'mountVehID'), ('doorMask', 'mountDoorMask'),
                       ('enteringCar', 'mountCarAnimated'), ('exitingCar', 'dismountCarAnimated'),
                       ('acted', 'mountActed')]:
        text = re.sub(r'(\.|->)transition\.' + field + r'\b', r'\1' + old, text)
    return text


def legacy_transition_body(text):
    text = legacy_transition_schema(text)
    names = {
        'state.phase': 's_mountPhase', 'state.timer': 's_mountTimer',
        'state.vehicleID': 's_mountVehID', 'state.doorMask': 's_mountDoorMask',
        'state.acted': 's_mountActed', 'state.enteringCar': 's_cur->mountCarAnimated',
        'state.exitingCar': 's_cur->dismountCarAnimated',
        'approachRight': 's_mountApproachRight', 'approachWalk': 's_mountApproachWalk',
        'approachLastDistance': 's_mountApproachLastDist', 'approachStall': 's_mountApproachStall',
        'approachFeet': 's_mountApproachFeet', 'approachYaw': 's_mountApproachYaw',
        'approachFlags': 's_mountApproachFlags', 'rightRequest': 's_mountRightRequest',
        'RightRequest': 'MountRightRequest', 'IsCar(': 'IsCarTransitionVehicle(',
        'StandingPoint(': 'CarTransitionStandingPoint(', 'PresentDoors(': 'PresentTransitionDoors(',
        'DriverClipAvailable(': 'DriverTransitionAvailable(', 'DoorSoundAllowed(': 'DoorTransitionSoundAllowed(',
        'Access::CurrentConfig()': 's_cfg', 'Access::DefaultConfig()': 's_cfgGlobal',
        'Access::ReadRide().driving': 's_driving', 'Access::ReadRide().ai': 's_aiDriving',
        'Access::ReadRide().vehicleID': 's_vehRefID', 'Access::CrosshairRef()': 'GetCrosshairRef()',
        'Access::CullPlayer(': 'SetPlayerTransitionCulled(',
        'Access::SetRevealFrames(0)': 's_uncullFrames = 0',
        'Finish(state)': 'FinishMountTransition()', 'SuspendApproach()': 's_mountApproachWalk = false',
        'ResolveVehicleRef(s_vehRefID)': 'ResolveVehicleRef()',
        'Begin(state, ': 'BeginMount(',
    }
    for old, new in names.items():
        text = re.sub(r'\b' + re.escape(old) + r'\b', new, text) if old.isidentifier() else text.replace(old, new)
    return text
