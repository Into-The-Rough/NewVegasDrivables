"""Reuse the textured workshop scene for front/rear bumper inspection."""

import runpy
from pathlib import Path

scene=runpy.run_path(str(Path(__file__).with_name('render_highwayman_bonnet.py')))
render=scene['render'];vehicle=scene['vehicle']
render('rear_audit',0,(-215,0,65) if vehicle=='death-car' else (-370,0,85),(-350,-170,100),260 if vehicle=='death-car' else 350)
render('front_bumper_audit',0,(215,0,50) if vehicle=='death-car' else (280,0,85),(350,-170,100),250 if vehicle=='death-car' else 350)
