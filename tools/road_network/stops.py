import numpy as np
from scipy.spatial import cKDTree


class StopPlanner:
    def __init__(self, corridor, support):
        self.corridor, self.support = corridor, support
        self.tree = cKDTree(corridor['points'])

    def supported(self, points):
        points = np.asarray(points).copy()
        points[:, 2] = self.support.height(points)
        if not np.isfinite(points).all():
            return None
        distance, nearest = self.tree.query(points)
        if distance.max() > 25:
            return None
        return points

    def turn(self, route):
        distance = np.r_[0, np.cumsum(np.linalg.norm(np.diff(route[:, :2], axis=0), axis=1))]
        for end in range(len(route)-1, 0, -1):
            if distance[-1]-distance[end] > 1400:
                break
            begin = np.searchsorted(distance, distance[end]-650)
            if begin >= end:
                continue
            parking, approach = route[end], route[begin]
            forward = parking-approach
            forward[2] = 0
            forward /= np.linalg.norm(forward)
            lateral = np.array([forward[1], -forward[0], 0.])
            for radius in (180, 220, 260):
                for side in (-1, 1):
                    right = lateral*side
                    centre = parking+right*radius
                    entry = parking+right*radius*2
                    p1, p2 = approach+forward*200, entry-forward*200
                    t = np.linspace(0, 1, 50)[:, None]
                    blend = (1-t)**3*approach+3*(1-t)**2*t*p1+3*(1-t)*t*t*p2+t**3*entry
                    theta = np.linspace(0, np.pi, 40)[1:, None]
                    arc = centre+right*radius*np.cos(theta)+forward*radius*np.sin(theta)
                    turn = self.supported(np.vstack((blend, arc)))
                    if turn is None:
                        continue
                    #a stop needs a nearby walkable activity area as well as a turning approach.
                    activity = self.supported(np.array([parking+right*200-forward*180]))
                    if activity is None:
                        continue
                    result = [turn[0]]
                    for p in turn[1:-1]:
                        if np.linalg.norm(p[:2]-result[-1][:2]) >= 32:
                            result.append(p)
                    if np.linalg.norm(turn[-1][:2]-result[-1][:2]) < 12:
                        result.pop()
                    result.append(turn[-1])
                    return end, begin, np.asarray(result), activity[0]
        raise ValueError('no supported turning approach and activity area near the stop')

    def routes(self, centreline):
        end, begin, loop, activity_end = self.turn(centreline)
        trimmed = centreline[:end+1]
        reverse = trimmed[::-1]
        other_end, other_begin, other_loop, activity_start = self.turn(reverse)
        first_index = len(trimmed)-other_end-1
        main = trimmed[first_index:]
        outward = np.vstack((centreline[first_index:begin], loop))
        returning = np.vstack((reverse[:other_begin], other_loop))
        return (outward, returning), (activity_start, activity_end), main
