import heapq

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components, dijkstra
from scipy.spatial import cKDTree

#steepest climb a patrol ride makes, about 27 degrees
kClimbGrade = .51


def connect(points, spacing, step=0, kerbs=None):
    if not len(points):
        return coo_matrix((0, 0)).tocsr(), np.empty(0, dtype=int), np.empty(0)
    tree = cKDTree(points[:, :2])
    pairs = tree.query_pairs(spacing*1.01, output_type="ndarray")
    delta = points[pairs[:, 1]] - points[pairs[:, 0]]
    planar = np.linalg.norm(delta[:, :2], axis=1)
    #a slope the wheels roll up, or a kerb within their climb allowance at a road piece's bevelled slab edge (bare ground has none)
    kerb = np.ones(len(pairs), dtype=bool) if kerbs is None else kerbs[pairs[:, 0]] | kerbs[pairs[:, 1]]
    valid = (planar > spacing*.9) & ((np.abs(delta[:, 2]) <= planar*kClimbGrade) | (kerb & (np.abs(delta[:, 2]) <= step)))
    pairs, delta = pairs[valid], delta[valid]
    length = np.linalg.norm(delta, axis=1)
    rows = np.concatenate((pairs[:, 0], pairs[:, 1]))
    cols = np.concatenate((pairs[:, 1], pairs[:, 0]))
    graph = coo_matrix((np.tile(length, 2), (rows, cols)), shape=(len(points), len(points))).tocsr()
    _, labels = connected_components(graph)
    #distance to the sampled surface boundary is a route preference, not vehicle clearance.
    degrees = np.diff(graph.indptr)
    boundary = np.flatnonzero(degrees < 4)
    width = np.zeros(len(points))
    heap = [(0., int(i)) for i in boundary]
    width[:] = np.inf
    width[boundary] = 0
    heapq.heapify(heap)
    while heap:
        distance, i = heapq.heappop(heap)
        if distance > width[i]:
            continue
        for j in graph.indices[graph.indptr[i]:graph.indptr[i+1]]:
            candidate = distance + spacing
            if candidate < width[j]:
                width[j] = candidate
                heapq.heappush(heap, (candidate, int(j)))
    width[~np.isfinite(width)] = 0
    return graph, labels, width


def trace(graph, points, width, start, end):
    weighted = graph.copy()
    rows = np.repeat(np.arange(len(points)), np.diff(graph.indptr))
    #prefer the middle of a surviving strip; do not turn the surface boundary into a lane.
    weighted.data *= 1 + 128 / (32 + np.minimum(width[rows], width[graph.indices]))
    distance, previous = dijkstra(weighted, indices=start, return_predecessors=True)
    if not np.isfinite(distance[end]):
        return []
    path = [int(end)]
    while path[-1] != start:
        path.append(int(previous[path[-1]]))
    return path[::-1]


def example(graph, points, labels, width):
    if not len(points):
        return []
    biggest = int(np.argmax(np.bincount(labels)))
    seed = int(np.flatnonzero(labels == biggest)[0])
    distances = dijkstra(graph, indices=seed)
    distances[~np.isfinite(distances)] = -1
    start = int(distances.argmax())
    distances = dijkstra(graph, indices=start)
    distances[~np.isfinite(distances)] = -1
    return trace(graph, points, width, start, int(distances.argmax()))


def route_length(points):
    return float(np.linalg.norm(np.diff(points, axis=0), axis=1).sum()) if len(points) > 1 else 0.


def recording_check(recording, points, labels, graph, width):
    if not len(points):
        return dict(name=recording.name, connected=False, reason="no recognised road surface")
    data = np.loadtxt(recording)[:, :3]
    distance, nearest = cKDTree(points[:, :2]).query(data[:, :2])
    z_error = np.abs(data[:, 2] - points[nearest, 2])
    close = (distance <= 192) & (z_error <= 192)
    ends = nearest[[0, -1]]
    connected = bool(close[0] and close[-1] and labels[ends[0]] == labels[ends[1]])
    route = trace(graph, points, width, int(ends[0]), int(ends[1])) if connected else []
    return dict(name=recording.stem, samples=len(data), near_surface=int(close.sum()),
                near_percent=round(100*close.mean(), 1), endpoint_offset=[round(float(x), 1) for x in distance[[0, -1]]],
                connected=connected, route_units=round(route_length(points[route])),
                points=np.round(data, 1).tolist(), generated=np.round(points[route], 1).tolist())
