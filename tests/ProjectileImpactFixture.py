"""Select production impact functions for existing shipped-mesh fixtures."""
import os
from pathlib import Path
import sys


def read_core(root):
    core = Path(os.environ.get('DRIVABLES_CORE_SOURCE', root / 'Drivables.cpp')).read_text()
    if 'ProjectileImpactHooks::InitHooks' not in core:
        return core
    sys.path.insert(0, str(root / 'tools'))
    from core_inventory import inventory
    owner = (root / 'drivables/ProjectileImpactHooks.cpp').read_text()

    def function(source, name):
        span = next(f for f in inventory(source)['functions'] if f['short'] == name)
        return '\n'.join(source.splitlines()[span['start'] - 1:span['end']]) + '\n'

    #the old fixtures compile these same functions in one translation unit
    hood = (root / 'drivables/HoodDamageRuntime.cpp').read_text() if 'HoodDamage::Update' in core else core
    helpers = function(hood, 'ApplyHoodShot').replace('\tvoid ApplyHoodShot(', '\tstatic void ApplyHoodShot(')
    helpers += function(hood, 'HoodHitCheck') + function(hood, 'MissingHood')
    helpers += owner[owner.index('\tstatic bool s_bonnetImpactBusy'):owner.index('\tstatic UInt32 CaptureBonnetShot')]
    helpers += function(owner, 'CaptureBonnetShot') + function(owner, 'CaptureGlassShot')
    helpers += '\n\n\t//projectile impacts carry the exact hit position\n'
    helpers += function(owner, 'AddImpactHook') + '\n\tstatic float s_parkedClaimWindow = 0;\n'
    return helpers + core
