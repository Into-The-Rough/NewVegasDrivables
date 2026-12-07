"""Shared authored surfaces for The Repconn Arena: render, collision, route and navigation."""
import math
from pathlib import Path

import numpy as np

CENTER = np.array([12288., 12288., 0.])
CELL = 4096.
HALF_WIDTH = 360.
WALL_HEIGHT = 210.
WALL_THICKNESS = 36.
DECK_DEPTH = 70.
SAMPLES = 768


def curve(t):
    t = np.asarray(t)
    return np.stack((6500*np.sin(t)*(1+.18*np.sin(t)),
                     4100*np.sin(2*t),
                     880+650*np.cos(t)+105*np.sin(3*t)**2+80*np.sin(2*t)), axis=-1)


class Circuit:
    def __init__(self):
        dense_t = np.linspace(0, 2*np.pi, 32769)
        dense = curve(dense_t)
        #racecore parameterises its route by horizontal distance
        arc = np.r_[0., np.cumsum(np.linalg.norm(np.diff(dense[:, :2], axis=0), axis=1))]
        self.length = float(arc[-1])
        self.s = np.linspace(0, self.length, SAMPLES+1)
        self.t = np.interp(self.s, arc, dense_t)
        self.p = curve(self.t)
        delta = curve(self.t+.0001)-curve(self.t-.0001)
        self.forward = delta[:, :2]/np.linalg.norm(delta[:, :2], axis=1)[:, None]
        self.right = np.column_stack((self.forward[:, 1], -self.forward[:, 0], np.zeros(len(self.t))))
        #bank the large and small lobes differently; keep the bridge/grid nearly level across
        self.bank = -np.radians(10)*np.sin(self.t)**3*(1+.18*np.sin(self.t))
        self.p[-1] = self.p[0]
        self.right[-1] = self.right[0]
        self.bank[-1] = self.bank[0]

    def edge(self, lateral, lift=0):
        result = self.p+self.right*lateral
        result[:, 2] += np.tan(self.bank)*lateral+lift
        return result

    def at(self, distance, lateral=0):
        f = distance % self.length/self.length*SAMPLES
        i, a = int(f), f % 1
        p = self.edge(lateral)
        return p[i]*(1-a)+p[i+1]*a


def strip(a, b, scale=512):
    v = np.stack((a, b), axis=1).reshape(-1, 3)
    length = np.r_[0., np.cumsum(np.linalg.norm(np.diff((a+b)/2, axis=0), axis=1))]/scale
    uv = [(u, j) for u in length for j in (0., 1.)]
    #right edge first, left edge second: upward winding
    f = [(2*i, 2*i+2, 2*i+3, 2*i+1) for i in range(len(a)-1)]
    return v.tolist(), f, uv


def join(parts):
    v, f, uv = [], [], []
    for verts, faces, coords in parts:
        offset = len(v)
        v.extend(verts); uv.extend(coords)
        f.extend(tuple(offset+i for i in face) for face in faces)
    return v, f, uv


def box(lo, hi):
    x, y, z = lo; X, Y, Z = hi
    vertices = [(x,y,z),(X,y,z),(X,Y,z),(x,Y,z),(x,y,Z),(X,y,Z),(X,Y,Z),(x,Y,Z)]
    faces = [(0,3,2,1),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)]
    v = [vertices[i] for f in faces for i in f]
    return v, [tuple(range(i, i+4)) for i in range(0,24,4)], [(0,0),(1,0),(1,1),(0,1)]*6


def ribbon(c, a, b, low, high):
    a,b=max(a,b),min(a,b)
    ar, br = c.edge(a, high), c.edge(b, high)
    al, bl = c.edge(a, low), c.edge(b, low)
    return join([strip(ar, br), strip(bl, al), strip(al, ar), strip(br, bl)])


def geometry(c):
    road = join([strip(c.edge(HALF_WIDTH-i*180),c.edge(HALF_WIDTH-(i+1)*180)) for i in range(4)]+
                [strip(c.edge(-HALF_WIDTH,-DECK_DEPTH),c.edge(HALF_WIDTH,-DECK_DEPTH)),
                 strip(c.edge(HALF_WIDTH,-DECK_DEPTH),c.edge(HALF_WIDTH)),
                 strip(c.edge(-HALF_WIDTH),c.edge(-HALF_WIDTH,-DECK_DEPTH))])
    walls = join([ribbon(c, HALF_WIDTH+WALL_THICKNESS, HALF_WIDTH, -DECK_DEPTH, WALL_HEIGHT),
                  ribbon(c, -HALF_WIDTH, -HALF_WIDTH-WALL_THICKNESS, -DECK_DEPTH, WALL_HEIGHT)])
    rails = join([ribbon(c, side*(HALF_WIDTH+30), side*(HALF_WIDTH+12), height, height+16)
                  for side in (-1,1) for height in (95, 178, 220)])
    #paint lies on the asphalt; there is no raised kerb to launch a kart
    paint = join([strip(c.edge(max(side*(HALF_WIDTH-10),side*(HALF_WIDTH-24)), .5),
                        c.edge(min(side*(HALF_WIDTH-10),side*(HALF_WIDTH-24)), .5))
                  for side in (-1,1)])
    supports = []
    for i in range(0, SAMPLES, 24):
        for side in (-1,1):
            p = c.edge(side*(HALF_WIDTH+18))[i]
            #no piers anywhere inside either crossing's road envelope
            if np.linalg.norm(p[:2]) < 1050:
                continue
            supports.append(box((p[0]-32,p[1]-32,-180), (p[0]+32,p[1]+32,p[2]-DECK_DEPTH)))
    #paired grandstands outside the circuit, with a gap for the bridge sightline
    stands = []
    for x0 in (-5300, 1600):
        for row in range(7):
            stands.append(box((x0,-5600-row*115,-180), (x0+2900,-5495-row*115,70+row*85)))
    #a launch gantry above the bridge: the inside opening is wider than the track
    for side in (-1,1):
        p = c.edge(side*(HALF_WIDTH+110))[0]
        supports.append(box((p[0]-24,p[1]-24,p[2]-DECK_DEPTH), (p[0]+24,p[1]+24,2140)))
    #sign faces the oncoming grid along the route, with a matching rear face
    right = c.right[0]; forward = np.r_[c.forward[0], 0.]
    sign = []
    for facing in (-1,1):
        center = c.p[0]+np.array([0,0,470])+forward*facing*20
        verts = [center+right*lateral+np.array([0,0,z])
                 for lateral,z in ((-570,0),(570,0),(570,170),(-570,170))]
        face = (0,1,2,3) if facing == -1 else (3,2,1,0)
        sign.append(([p.tolist() for p in verts],[face],[(0,0),(1,0),(1,1),(0,1)]))
    #eight grid boxes, tangent-aligned and draped onto the banked surface
    grid = []
    for row in range(4):
        for side in (-1,1):
            s = -500-row*400; lateral = side*165
            for a,b in ((-66,-60),(60,66)):
                grid.append(strip(np.array([c.at(s-80,lateral+b), c.at(s+80,lateral+b)])+[0,0,.7],
                                  np.array([c.at(s-80,lateral+a), c.at(s+80,lateral+a)])+[0,0,.7]))
            grid.append(strip(np.array([c.at(s+74,lateral+66),c.at(s+80,lateral+66)])+[0,0,.7],
                              np.array([c.at(s+74,lateral-66),c.at(s+80,lateral-66)])+[0,0,.7]))
    for row in range(2):
        for column in range(16):
            if (row+column)%2: continue
            a=HALF_WIDTH-column*45; b=a-45; start=(row-1)*45
            grid.append(strip(np.array([c.at(start,a),c.at(start+45,a)])+[0,0,.7],
                              np.array([c.at(start,b),c.at(start+45,b)])+[0,0,.7]))
    rockets=[]
    for x in (-3600,4600):
        supports.append(box((x-280,-280,-184),(x+280,280,10)))
        rings=[(0,100),(140,160),(1250,160),(1460,115),(1700,1)]
        verts=[(x+r*math.cos(a),r*math.sin(a),z) for z,r in rings for a in np.linspace(0,2*np.pi,33)]
        faces=[(j*33+i,j*33+i+1,(j+1)*33+i+1,(j+1)*33+i) for j in range(4) for i in range(32)]
        rockets.append((verts,faces,[(i/32,j/4) for j in range(5) for i in range(33)]))
        for angle in (0,2*np.pi/3,4*np.pi/3):
            r=np.array([math.cos(angle),math.sin(angle),0])
            side=np.array([-r[1],r[0],0])*9
            center=np.array([x,0,0])
            fin=[center+r*130+[0,0,500],center+r*330+[0,0,30],center+r*130+[0,0,90]]
            verts=[(v+s).tolist() for s in (-side,side) for v in fin]
            rockets.append((verts,[(0,2,1),(3,4,5),(0,1,4,3),(1,2,5,4),(2,0,3,5)],[(0,0)]*6))
    return dict(asphalt=road, wall=walls, steel=join([rails,join(supports),join(rockets)]),
                paint=join([paint,join(grid)]), stands=join(stands), sign=join(sign))


def tile_origin(key):
    return np.array([key[0]*CELL+CELL/2, key[1]*CELL+CELL/2, 0.])


def tiles(mesh):
    #a reference draws only while its own cell is loaded, so each face goes to the cell holding its centre
    vertices, faces, uv = mesh
    world = np.asarray(vertices, dtype=float)+CENTER
    groups = {}
    for face in faces:
        x, y = world[list(face)].mean(axis=0)[:2]
        groups.setdefault((int(x//CELL), int(y//CELL)), []).append(face)
    out = {}
    for key, group in groups.items():
        used = sorted({i for f in group for i in f})
        remap = {old: new for new, old in enumerate(used)}
        out[key] = ((world[used]-tile_origin(key)).tolist(), [tuple(remap[i] for i in f) for f in group],
                    [uv[i] for i in used])
    return out


def tile_files(folder):
    #(path, cell) for every shipped track tile
    return [(path, (int(path.stem[-2]), int(path.stem[-1]))) for path in sorted(Path(folder).glob('repconn_arena_[0-9][0-9].nif'))]


def triangles(mesh):
    vertices, faces, _ = mesh
    return np.array(vertices), np.array([(f[0], f[i], f[i+1]) for f in faces for i in range(1,len(f)-1)])


def navigation(c):
    #inset from the walls, with both bridge decks kept at their actual heights
    bounds=np.linspace(HALF_WIDTH-45,-HALF_WIDTH+45,5)
    return join([strip(c.edge(a),c.edge(b)) for a,b in zip(bounds[:-1],bounds[1:])])
