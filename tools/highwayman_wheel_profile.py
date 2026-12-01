"""The Highwayman wheel's cross-section, shared by the sheet painter and the donor projection.

PROFILE runs from the hub centre outward over the dish, the rim lip, the outer
sidewall and the tread, then back down the inner sidewall to the barrel, as
(radius, axle offset) pairs in the wheel's local frame. remap_highwayman_wheels.py
maps every wheel vertex to its nearest point along it."""

import numpy as np


PROFILE = ((0.0, 8.0), (7.0, 8.0), (13.0, 6.5), (16.5, 5.2), (24.0, 9.0), (26.0, 6.5), (27.0, 0.0),
	(26.0, -6.5), (24.0, -9.0), (16.5, -5.0), (16.0, 0.0))
SEGMENTS = ("cap", "dish", "lip", "sidewall", "shoulder", "tread", "tread", "shoulder", "sidewall", "barrel")


def profile_lengths():
	points = np.array(PROFILE, np.float32)
	steps = np.linalg.norm(np.diff(points, axis=0), axis=1)
	return points, np.concatenate([[0], np.cumsum(steps)])


def profile_radius(s):
	points, cumulative = profile_lengths()
	return np.interp(s, cumulative, points[:, 0])


def segment_of(s):
	_, cumulative = profile_lengths()
	return np.clip(np.searchsorted(cumulative, s, side="right") - 1, 0, len(SEGMENTS) - 1)
