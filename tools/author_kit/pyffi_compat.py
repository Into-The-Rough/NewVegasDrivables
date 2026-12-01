import time


def load_nif():
    #pyffi 2.2.3 uses the removed clock function only to time its XML schema load
    if not hasattr(time, 'clock'):
        time.clock = time.perf_counter
    from pyffi.formats.nif import NifFormat
    return NifFormat
