"""Fit the fire engine's dashboard, steering and pedals from the Flatbed control parts."""
from build_corvega_controls import main
from build_flatbed_controls import PARTS

if __name__ == '__main__':
    main(PARTS, 'truck_fire')
