"""Minimal GLB reader: flattens a glTF scene into world-space primitives.

Each primitive is returned as dict(top=<top-level node name>, mat=<material index>,
V=(n,3) float64 world positions [m], N=(n,3) normals or None, F=(m,3) int indices).
"""
import json, struct
import numpy as np

CTYPE = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16,
         5125: np.uint32, 5126: np.float32}
NCOMP = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


def load(path):
    d = open(path, 'rb').read()
    jl = struct.unpack('<I', d[12:16])[0]
    j = json.loads(d[20:20 + jl])
    off = 20 + jl
    bl = struct.unpack('<I', d[off:off + 4])[0]
    binbuf = d[off + 8: off + 8 + bl]
    return j, binbuf


def accessor(j, buf, i):
    a = j['accessors'][i]
    bv = j['bufferViews'][a['bufferView']]
    dt = CTYPE[a['componentType']]
    nc = NCOMP[a['type']]
    start = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = bv.get('byteStride', 0)
    cnt = a['count']
    isz = np.dtype(dt).itemsize
    if stride and stride != nc * isz:
        raw = np.frombuffer(buf, np.uint8, count=stride * cnt, offset=start).reshape(cnt, stride)
        arr = raw[:, :nc * isz].copy().view(dt).reshape(cnt, nc)
    else:
        arr = np.frombuffer(buf, dt, count=cnt * nc, offset=start).reshape(cnt, nc)
    return arr


def trs(n):
    if 'matrix' in n:
        return np.array(n['matrix'], float).reshape(4, 4).T
    M = np.eye(4)
    t = n.get('translation', [0, 0, 0])
    r = n.get('rotation', [0, 0, 0, 1])
    s = n.get('scale', [1, 1, 1])
    x, y, z, w = r
    R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                  [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                  [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    M[:3, :3] = R * np.array(s)
    M[:3, 3] = t
    return M


def flatten(path):
    j, buf = load(path)
    prims = []
    root = j['scenes'][j.get('scene', 0)]['nodes']

    def walk(i, M, top):
        n = j['nodes'][i]
        Mi = M @ trs(n)
        if 'mesh' in n:
            for p in j['meshes'][n['mesh']]['primitives']:
                if p.get('mode', 4) != 4:
                    continue
                V = accessor(j, buf, p['attributes']['POSITION']).astype(float)
                N = accessor(j, buf, p['attributes']['NORMAL']).astype(float) if 'NORMAL' in p['attributes'] else None
                if 'indices' in p:
                    F = accessor(j, buf, p['indices']).astype(np.int64).reshape(-1, 3)
                else:
                    F = np.arange(len(V)).reshape(-1, 3)
                Vw = (Mi[:3, :3] @ V.T).T + Mi[:3, 3]
                Nw = None
                if N is not None:
                    Rn = np.linalg.inv(Mi[:3, :3]).T
                    Nw = (Rn @ N.T).T
                    Nw /= np.maximum(np.linalg.norm(Nw, axis=1, keepdims=True), 1e-12)
                if np.linalg.det(Mi[:3, :3]) < 0:
                    F = F[:, ::-1]
                prims.append(dict(top=top, mat=p.get('material', -1), V=Vw, N=Nw, F=F))
        for c in n.get('children', []):
            walk(c, Mi, top)

    for r in root:
        rn = j['nodes'][r]
        M = trs(rn)
        if 'mesh' in rn:
            walk(r, np.eye(4), rn.get('name', 'root'))
        for k, c in enumerate(rn.get('children', [])):
            name = j['nodes'][c].get('name') or f'node{c}'
            walk(c, M, (name, c))
    return j, prims
