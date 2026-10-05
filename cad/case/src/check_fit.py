"""Interference and assembly-order checks for the case.

Every connected solid of every part is wrapped in its convex hull and intersected with the
case parts. A hull hit is then re-checked with 1 mm slab hulls (vertices + edge/plane
crossings per slab), which removes the false positives a single hull gives for long,
L-shaped parts such as the right-angle reset switch.

  python cad/case/src/check_fit.py
"""
import collections
import numpy as np
import trimesh
from manifold3d import Manifold, OpType
import build_cad as B

B.main()
base, lid = B.build_case()
S = B.S
TOL = 0.01          # mm^3


def to_case(V):                                   # viewer frame -> CSG frame
    return np.stack([V[:, 0], -V[:, 2], V[:, 1]], axis=1)


def hull_of(P):
    if len(P) < 4:
        return None
    try:
        h = Manifold.hull_points(P)
        return h if h.volume() > 1e-6 else None
    except Exception:
        return None


def slab_hulls(P, F, step=1.0):
    ax = int(np.argmax(P.max(0) - P.min(0)))
    lo, hi = P[:, ax].min(), P[:, ax].max()
    cuts = np.arange(lo + step, hi, step)
    E = np.unique(np.sort(np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), axis=1), axis=0)
    a, b = P[E[:, 0]], P[E[:, 1]]
    extra = []
    for c in cuts:                                 # edge / plane crossings belong to both neighbours
        s = (a[:, ax] - c) * (b[:, ax] - c) < 0
        if s.any():
            t = (c - a[s, ax]) / (b[s, ax] - a[s, ax])
            extra.append(a[s] + (b[s] - a[s]) * t[:, None])
    Q = np.vstack([P] + extra) if extra else P
    edges = np.concatenate([[lo - 1e-6], cuts, [hi + 1e-6]])
    out = []
    for k in range(len(edges) - 1):
        sel = (Q[:, ax] >= edges[k] - 1e-6) & (Q[:, ax] <= edges[k + 1] + 1e-6)
        h = hull_of(Q[sel])
        if h is not None:
            out.append(h)
    return out


# ---- solids per part
solids = collections.defaultdict(list)            # pid -> [(hull, P, F)]
grp = {p['id']: p['group'] for p in S.parts}
for p in S.parts:
    if p['group'] in ('base', 'lid', 'basehw'):
        continue
    Vs, Fs, off = [], [], 0
    for c in p['chunks']:
        Vs.append(c['V']); Fs.append(c['F'] + off); off += len(c['V'])
    V, F = np.vstack(Vs), np.vstack(Fs)
    uq, inv = np.unique(np.round(V * 1e3).astype(np.int64), axis=0, return_inverse=True)
    Fw, Vw = inv.ravel()[F], to_case(uq / 1e3)
    m = trimesh.Trimesh(Vw, Fw, process=False)
    for comp in trimesh.graph.connected_components(m.face_adjacency, nodes=np.arange(len(Fw)), min_len=1):
        vid = np.unique(Fw[comp])
        remap = -np.ones(len(Vw), np.int64); remap[vid] = np.arange(len(vid))
        h = hull_of(Vw[vid])
        if h is not None:
            solids[p['id']].append((h, Vw[vid], remap[Fw[comp]]))


def overlap(pid, other, sweep=None):
    """Intersection volume of part pid with manifold `other`; optional sweep vector (z)."""
    tot = 0.0
    for h, P, F in solids[pid]:
        hh = Manifold.batch_hull([h, h.translate([0, 0, sweep])]) if sweep else h
        if (hh ^ other).volume() <= TOL:
            continue
        for sh in slab_hulls(P, F):
            s2 = Manifold.batch_hull([sh, sh.translate([0, 0, sweep])]) if sweep else sh
            tot += (s2 ^ other).volume()
    return tot


def report(title, hits):
    print('%-34s %s' % (title, ', '.join('%s %.3f mm3' % h for h in hits) if hits else 'clear'))


report('parts vs base / lid (seated):',
       [(k + '/' + n, v) for k in solids for n, cm in (('base', base), ('lid', lid)) if (v := overlap(k, cm)) > TOL])

skip = {('J1', 'J2'), ('SCREW_M2S', 'STANDOFF'), ('PCB_SIPM', 'STANDOFF'), ('PCB_SIPM', 'J2'), ('J1', 'PCB_MAIN')}
hits = []
for a in [k for k in solids if grp[k] == 'sipm']:
    ua = Manifold.batch_boolean([s[0] for s in solids[a]], OpType.Add)
    for b in [k for k in solids if grp[k] in ('main', 'nano')]:
        if (a, b) not in skip and (v := overlap(b, ua)) > TOL:
            hits.append((a + '/' + b, v))
report('SiPM board vs main board:', hits)

stack = ('SCINT', 'FOAM', 'OPTPAD', 'PADS4')
us = Manifold.batch_boolean([s[0] for k in stack for s in solids[k]], OpType.Add)
report('scintillator stack vs parts:', [(k, v) for k in solids if k not in stack and (v := overlap(k, us)) > TOL])

report('main board lowered into base:', [(k, v) for k in solids if grp[k] in ('main', 'nano') and (v := overlap(k, base, 40)) > TOL])
report('lid lowered over the stack:', [(k, v) for k in solids if (v := overlap(k, lid, -60)) > TOL])

print('\nminimum clearance to the case [mm]')
for k in ('U3', 'OLED1', 'RESET1', 'PCB_MAIN', 'J8', 'J3', 'J7', 'R10', 'TP1', 'SCINT', 'FOAM'):
    u = Manifold.batch_boolean([h for _, P, F in solids[k] for h in slab_hulls(P, F)], OpType.Add)
    print('  %-9s base %.2f   lid %.2f' % (k, u.min_gap(base, 5.0), u.min_gap(lid, 5.0)))
print('  (5.00 = 5 mm or more; PCB_MAIN/base 0 = board resting on the bosses, FOAM/lid 0 = foam pressed by the ceiling)')
