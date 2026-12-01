"""Fit the Flatbed's dashboard, steering and pedals from native car controls."""

from build_corvega_controls import main

PARTS = {
    'TruckDashboard': ('highwayman', 'HighwaymanBody3', (3,), 800, (120, 17, 112)),
    'TruckInstruments': ('highwayman', 'HighwaymanBody1_Body', (0, 1, 2, 3), 832, (120, 17, 112)),
    'TruckSteering': ('highwayman', 'HighwaymanBody2', (2, 3, 4, 5, 6, 7, 8), 1068, (120, 17, 112)),
    'TruckPedals': ('buggy_736', 'Type73601Interior', (1, 2, 3, 5, 6, 7, 9), 162, (101.24, 28.6, 113)),
}


if __name__ == '__main__':
    main(PARTS, 'truck_flatbed')
