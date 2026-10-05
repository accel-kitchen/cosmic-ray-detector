"""Assemble the v2.1 detector (main board + stacked SiPM board + scintillator) and
design a 3D-printable two-part case around it.

Coordinate frames
  KiCad board  : kx (right), ky (down on screen), h (up, F side = +h)
  viewer (GLB) : X = kx, Y = h, Z = ky   [mm]  (same as KiCad's GLB export)
  case/CSG     : X = kx, Y = -ky, Z = h  (right-handed, used for manifold3d)
"""
import json, math, struct, gzip, base64, os, sys, collections
import numpy as np
import trimesh
from manifold3d import Manifold, CrossSection, JoinType
import glbio

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(HERE, 'work')                       # KiCad exports (GLB, layer SVGs) + intermediates
PROJ = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
CASE_DIR = os.path.join(PROJ, 'cad', 'case')
PCB_FILE = os.path.join(PROJ, 'cosmic-ray-detector.kicad_pcb')


def load_footprints(path=PCB_FILE):
    """Read ref / value / position / side of every footprint (read-only parse of the .kicad_pcb)."""
    import re
    pcb = open(path, encoding='utf-8').read()
    out = {}
    for f in re.split(r'\n\t\(footprint ', pcb)[1:]:
        ref = re.search(r'\(property "Reference" "([^"]+)"', f).group(1)
        val = re.search(r'\(property "Value" "([^"]+)"', f).group(1)
        at = re.search(r'\n\t\t\(at ([-\d.]+) ([-\d.]+)(?: ([-\d.]+))?\)', f)
        out[ref] = dict(ref=ref, value=val, lib=f.split('\n')[0].strip().strip('"'),
                        x=float(at.group(1)), y=float(at.group(2)), rot=float(at.group(3) or 0),
                        layer=re.search(r'\n\t\t\(layer "([^"]+)"\)', f).group(1))
    return out


FP = load_footprints()

# ----------------------------------------------------------------------------- stack-up
BOARD_T = 1.51            # FR4 body in KiCad's GLB (copper+mask brings it to ~1.6)
TOP_SEAT = 1.595          # F-side component seating plane
BOT_SEAT = -0.085         # B-side component seating plane
STANDOFF = 10.0           # M2x10 hex standoff, main board top -> SiPM board bottom
SIPM_DX, SIPM_DY = -46.0, 13.0          # panel -> stacked position (aligned on M2 holes)
SIPM_DZ = 1.6 + STANDOFF                 # SiPM board bottom height (11.6)
SIPM_TOP = SIPM_DZ + TOP_SEAT            # SiPM board top seating plane (13.195)
SIPM_PKG = 0.65                          # MICROFC-60035-SMT package height
OPT_PAD = 1.5                            # optical silicone pad (clears the M2 screw heads)
SC_SIZE, SC_T = 50.0, 10.0
SC_CX, SC_CY = 126.0 + SIPM_DX, 56.0 + SIPM_DY   # over the SiPM: (80, 69)
SC_Z0 = SIPM_TOP + SIPM_PKG + OPT_PAD    # 15.345
SC_Z1 = SC_Z0 + SC_T                     # 25.345

# ----------------------------------------------------------------------------- case params
T = 2.0
IX0, IX1 = 39.3, 114.6     # interior (USB-C face ~39.8 / OLED glass 114.2)
IY0, IY1 = 33.3, 101.7     # interior (board edges 34 / 101)
OX0, OX1, OY0, OY1 = IX0 - T, IX1 + T, IY0 - T, IY1 + T
R_IN = 1.0
ZB, ZF, ZS, ZC, ZT = -21.5, -19.5, -3.0, 29.0, 31.0
POST_OFF, POST_R = 3.0, 4.5
POSTS = [(IX0 - POST_OFF, IY0 - POST_OFF), (IX0 - POST_OFF, IY1 + POST_OFF),
         (IX1 + POST_OFF, IY0 - POST_OFF), (IX1 + POST_OFF, IY1 + POST_OFF)]
BOSSES = [(91, 39), (91, 96), (62.5, 63), (90, 54), (90, 84)]   # main-board M2 holes
JACK_X = [48.97, 59.97, 70.97, 81.97]; JACK_Z = 4.1; JACK_R = 3.75
USB = dict(y0=40.12, y1=53.12, z0=-18.5, z1=-10.1)            # Nano ESP32 USB-C
SD = dict(y0=84.3, y1=96.3, z1=-0.25)                          # microSD card slot
RESET = dict(y=42.0, z=5.6, r=2.1)                             # TL1105 plunger (dia 3.25)
LED = dict(y=50.24, z=8.4, r=1.6)
OLED_WIN = dict(y0=58.6, y1=81.8, z0=7.0, z1=20.5)
TRIM = (62.0, 69.54)                                           # R10 gain trimmer (B side)
SMA = dict(y=70.0, z=16.0, r=3.25)
VENT_X = [58.0 + 3.5 * i for i in range(8)]
FEET = [(45.0, 39.0), (45.0, 96.0), (108.0, 39.0), (108.0, 96.0)]

SEG = 48


# ----------------------------------------------------------------------------- CSG helpers
def k2c(x, y):
    return (x, -y)


def box(x0, x1, y0, y1, z0, z1):
    return Manifold.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, -y1, z0])


def cyl(cx, cy, z0, z1, r, r2=None, seg=SEG):
    return Manifold.cylinder(z1 - z0, r, r if r2 is None else r2, seg).translate([cx, -cy, z0])


def rrect(x0, x1, y0, y1, r, seg=32):
    r = min(r, (x1 - x0) / 2 - 1e-3, (y1 - y0) / 2 - 1e-3)
    if r <= 0:
        return CrossSection.square([x1 - x0, y1 - y0]).translate([x0, -y1])
    return (CrossSection.square([x1 - x0 - 2 * r, y1 - y0 - 2 * r]).translate([x0 + r, -y1 + r])
            .offset(r, JoinType.Round, 2.0, seg))


def prism(cs, z0, z1):
    return cs.extrude(z1 - z0).translate([0, 0, z0])


def xcyl(y, z, r, x0, x1, seg=SEG):          # cylinder along +X (KiCad y,z)
    return Manifold.cylinder(x1 - x0, r, r, seg).rotate([0, 90, 0]).translate([x0, -y, z])


def ycyl(x, z, r, y0, y1, seg=SEG):          # cylinder along KiCad +y
    return Manifold.cylinder(y1 - y0, r, r, seg).rotate([90, 0, 0]).translate([x, -y0, z])


def xslot(y0, y1, z0, z1, r, x0, x1):        # rounded rectangle (y,z) extruded along X
    cs = rrect(y0, y1, z0, z1, r)            # in (y, -z) of a temp frame
    m = cs.extrude(x1 - x0)                  # temp: X'=y, Y'=-z, Z'=x
    # map temp (X', Y', Z') -> case (Z', -X', -Y')  i.e. x=Z', yc=-y=-X', z=-Y'
    M = np.array([[0, 0, 1, x0], [-1, 0, 0, 0], [0, -1, 0, 0]], float)
    return m.transform(M)


def yslot(x0, x1, z0, z1, r, y0, y1):        # rounded rectangle (x,z) extruded along KiCad y
    cs = rrect(x0, x1, -z1, -z0, r)          # temp X'=x, Y'=z
    m = cs.extrude(y1 - y0)                  # Z' = depth
    # case: x = X', yc = -(y0 + Z'), z = Y'   (proper rotation)
    M = np.array([[1, 0, 0, 0], [0, 0, -1, -y0], [0, 1, 0, 0]], float)
    return m.transform(M)


def chamfer_top(cs_full, cs_inset, z0, zc, z1):
    a = prism(cs_full, z0, zc)
    b = Manifold.batch_hull([prism(cs_full, zc - 0.01, zc), prism(cs_inset, z1 - 0.01, z1)])
    return a + b


def chamfer_bot(cs_full, cs_inset, z0, zc, z1):
    a = prism(cs_full, zc, z1)
    b = Manifold.batch_hull([prism(cs_inset, z0, z0 + 0.01), prism(cs_full, zc, zc + 0.01)])
    return a + b


def union(ms):
    return Manifold.batch_boolean(ms, __import__('manifold3d').OpType.Add) if len(ms) > 1 else ms[0]


# ----------------------------------------------------------------------------- the case
def build_case():
    outer = rrect(OX0, OX1, OY0, OY1, R_IN + T)
    outer_in = rrect(OX0 + 1.0, OX1 - 1.0, OY0 + 1.0, OY1 - 1.0, R_IN + T - 1.0)
    inner = rrect(IX0, IX1, IY0, IY1, R_IN)

    def post(cx, cy, z0, z1, top=False, bot=False):
        c = 1.0
        parts = [cyl(cx, cy, z0 + (c if bot else 0), z1 - (c if top else 0), POST_R)]
        if top:
            parts.append(cyl(cx, cy, z1 - c, z1, POST_R, POST_R - c))
        if bot:
            parts.append(cyl(cx, cy, z0, z0 + c, POST_R - c, POST_R))
        return union(parts)

    # ---------------- base (tray)
    base = chamfer_bot(outer, outer_in, ZB, ZB + 1.0, ZS)
    base = union([base] + [post(px, py, ZB, ZS, bot=True) for px, py in POSTS])
    # cavity: full interior below, a 1.4 mm ledge (45 deg underside) carries the lip at the top
    ledge = rrect(IX0 + 1.4, IX1 - 1.4, IY0 + 1.4, IY1 - 1.4, 0.4)
    base = base - prism(inner, ZF, ZS - 4.4)
    base = base - Manifold.batch_hull([prism(inner, ZS - 4.41, ZS - 4.4), prism(ledge, ZS - 3.0, ZS - 2.99)])
    base = base - prism(ledge, ZS - 3.0, ZS + 1)
    # lid locating lip
    lip_o = rrect(IX0 + 0.2, IX1 - 0.2, IY0 + 0.2, IY1 - 0.2, 0.8)
    lip_i = rrect(IX0 + 1.4, IX1 - 1.4, IY0 + 1.4, IY1 - 1.4, 0.3)
    lip = prism(lip_o, ZS - 0.5, ZS + 2.2) - prism(lip_i, ZS - 4, ZS + 3)
    lip = lip - box(IX0 - 1, IX0 + 6, SD['y0'] - 1.5, SD['y1'] + 1.5, ZS - 1, ZS + 3)   # SD card path
    base = base + lip
    # notch in ledge + lip so the Nano's USB-C (overhangs the board edge) passes when the board is lowered in
    base = base - box(IX0 - 0.5, IX0 + 2.2, 41.4, 51.8, ZS - 4.6, ZS + 3)
    # tongue that fills the reset U-slot below the plunger
    base = base + box(IX1 - 0.01, OX1, RESET['y'] - 1.9, RESET['y'] + 1.9, ZS - 0.5, RESET['z'] - 2.1)
    # board bosses (M2 heat-set inserts)
    for bx, by in BOSSES:
        base = base + cyl(bx, by, ZF - 0.5, 0.0, 2.75) + cyl(bx, by, ZF - 0.5, ZF + 3.0, 4.0, 2.75)
    for bx, by in BOSSES:
        base = base - cyl(bx, by, -5.0, 0.5, 1.6, seg=32)
    # USB-C opening
    base = base - xslot(USB['y0'], USB['y1'], USB['z0'], USB['z1'], 2.5, OX0 - 1, IX0 + 1)
    base = base - Manifold.batch_hull([
        xslot(USB['y0'], USB['y1'], USB['z0'], USB['z1'], 2.5, OX0 + 0.8, OX0 + 0.81),
        xslot(USB['y0'] - 0.8, USB['y1'] + 0.8, USB['z0'] - 0.8, USB['z1'] + 0.8, 3.3, OX0 - 0.01, OX0)])
    # R10 gain-trimmer access hole (with countersink)
    base = base - cyl(TRIM[0], TRIM[1], ZB - 1, ZF + 1, 2.5)
    base = base - cyl(TRIM[0], TRIM[1], ZB - 0.01, ZB + 1.0, 3.5, 2.5)
    # floor vents under the Nano ESP32 (convection with the lid slits)
    for i in range(6):
        x = 51.0 + 4.0 * i
        base = base - prism(rrect(x - 0.8, x + 0.8, 41.0, 52.0, 0.8), ZB - 1, ZF + 1)
    # rubber-foot recesses
    for fx, fy in FEET:
        base = base - cyl(fx, fy, ZB - 1, ZB + 0.6, 5.25)
    # corner screws: counterbore + clearance
    for px, py in POSTS:
        base = base - cyl(px, py, ZB - 1, ZB + 4.0, 3.2) - cyl(px, py, ZB, ZS + 1, 1.7, seg=32)
    # microSD finger recess (shared with the lid)
    base = base - xcyl(90.3, ZS, 7.0, OX0 - 1, OX0 + 1.0, seg=64)

    # ---------------- lid (cover)
    lid = chamfer_top(outer, outer_in, ZS, ZT - 1.2, ZT)
    lid = union([lid] + [post(px, py, ZS, ZT, top=True) for px, py in POSTS])
    lid = lid - prism(inner, ZS - 1, ZC)
    for px, py in POSTS:
        lid = lid - cyl(px, py, ZS - 1, ZS + 6.0, 2.0, seg=32)      # M3 heat-set insert
    # scintillator locating frame + OLED back-stop rib hanging from the ceiling
    fo = rrect(SC_CX - 26.2, SC_CX + 26.2, SC_CY - 26.2, SC_CY + 26.2, 0.5)
    fi = rrect(SC_CX - 25.5, SC_CX + 25.5, SC_CY - 25.5, SC_CY + 25.5, 0.2)
    lid = lid + (prism(fo, 23.5, ZC + 0.5) - prism(fi, 23.0, ZC + 1))
    lid = lid + box(109.6, 110.6, 58.5, 82.0, 23.0, ZC + 0.5)
    # jacks on +y
    for jx in JACK_X:
        lid = lid - ycyl(jx, JACK_Z, JACK_R, IY1 - 1, OY1 + 1)
        lid = lid - Manifold.batch_hull([ycyl(jx, JACK_Z, JACK_R, OY1 - 0.8, OY1 - 0.79),
                                         ycyl(jx, JACK_Z, JACK_R + 0.8, OY1, OY1 + 0.01)])
    # vents on -y (BME280 / buzzer side)
    for vx in VENT_X:
        lid = lid - yslot(vx - 0.8, vx + 0.8, 2.5, 10.5, 0.79, OY0 - 1, IY0 + 1)
    # +x: OLED window (45 deg chamfer outside), reset U-slot, LED window
    w = OLED_WIN
    lid = lid - xslot(w['y0'], w['y1'], w['z0'], w['z1'], 1.0, IX1 - 1, OX1 + 1)
    lid = lid - Manifold.batch_hull([xslot(w['y0'], w['y1'], w['z0'], w['z1'], 1.0, OX1 - 1.0, OX1 - 0.99),
                                     xslot(w['y0'] - 1, w['y1'] + 1, w['z0'] - 1, w['z1'] + 1, 2.0, OX1, OX1 + 0.01)])
    lid = lid - box(IX1 - 1, OX1 + 1, RESET['y'] - RESET['r'], RESET['y'] + RESET['r'], ZS - 1, RESET['z'])
    lid = lid - xcyl(RESET['y'], RESET['z'], RESET['r'], IX1 - 1, OX1 + 1)
    lid = lid - xcyl(LED['y'], LED['z'], LED['r'], IX1 - 1, OX1 + 1, seg=32)
    # -x: microSD slot (notch from the split line) + finger recess, SMA knock-out
    lid = lid - xslot(SD['y0'], SD['y1'], ZS - 2, SD['z1'], 0.8, OX0 - 1, IX0 + 1)
    lid = lid - xcyl(90.3, ZS, 7.0, OX0 - 1, OX0 + 1.0, seg=64)
    lid = lid - xcyl(SMA['y'], SMA['z'], SMA['r'], OX0 - 1, OX0 + T - 0.6)
    # top: engraved outline of the 50x50 detection area
    go = rrect(SC_CX - 26.4, SC_CX + 26.4, SC_CY - 26.4, SC_CY + 26.4, 1.0)
    gi = rrect(SC_CX - 25.6, SC_CX + 25.6, SC_CY - 25.6, SC_CY + 25.6, 0.2)
    lid = lid - (prism(go, ZT - 0.5, ZT + 1) - prism(gi, ZT - 1, ZT + 2))
    return base, lid


# ----------------------------------------------------------------------------- mesh plumbing
def man_to_glb(m):
    mesh = m.to_mesh()
    V = np.asarray(mesh.vert_properties, dtype=np.float64)[:, :3]
    F = np.asarray(mesh.tri_verts, dtype=np.int64)
    return np.stack([V[:, 0], V[:, 2], -V[:, 1]], axis=1), F


def man_to_print(m, flip=False):
    if flip:
        m = m.rotate([180, 0, 0])
    bb = m.bounding_box()
    m = m.translate([-(bb[0] + bb[3]) / 2, -(bb[1] + bb[4]) / 2, -bb[2]])
    mesh = m.to_mesh()
    return np.asarray(mesh.vert_properties)[:, :3], np.asarray(mesh.tri_verts)


def write_stl(path, V, F):
    tri = V[F]
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    rec = np.zeros(len(F), dtype=[('n', '<f4', 3), ('v', '<f4', (3, 3)), ('a', '<u2')])
    rec['n'] = n; rec['v'] = tri
    with open(path, 'wb') as f:
        f.write(b'cosmic-ray-detector v2.1 case'.ljust(80, b' '))
        f.write(struct.pack('<I', len(F)))
        f.write(rec.tobytes())


def lin2srgb(c):
    c = np.clip(np.asarray(c, float), 0, 1)
    return np.where(c <= 0.0031308, 12.92 * c, 1.055 * np.power(c, 1 / 2.4) - 0.055)


def hexcol(rgb):
    r, g, b = [int(round(255 * x)) for x in rgb[:3]]
    return '#%02x%02x%02x' % (r, g, b)


# ----------------------------------------------------------------------------- scene model
class Scene:
    def __init__(self):
        self.mats, self.matidx = [], {}
        self.parts = []

    def mat(self, key, color, metal=0.0, rough=0.6, opacity=1.0, tex=None, cap=None, side='double'):
        if key not in self.matidx:
            self.matidx[key] = len(self.mats)
            self.mats.append(dict(key=key, color=color, metal=round(metal, 3), rough=round(rough, 3),
                                  opacity=opacity, tex=tex, cap=cap, side=side))
        return self.matidx[key]

    def part(self, pid, name, group, info='', board=None):
        p = dict(id=pid, name=name, group=group, info=info, board=board, chunks=[])
        self.parts.append(p)
        return p

    @staticmethod
    def add(p, mat, V, F, uv=None):
        if len(F) == 0:
            return
        p['chunks'].append(dict(mat=mat, V=np.asarray(V, float), F=np.asarray(F, np.int64),
                                uv=None if uv is None else np.asarray(uv, float)))


S = Scene()
M_FR4 = S.mat('fr4', '#b9b48a', rough=0.8, cap='#cdbf8e')
M_PCBF = S.mat('pcbF', '#2f6b47', rough=0.55, tex='F', cap='#cdbf8e')
M_PCBB = S.mat('pcbB', '#2f6b47', rough=0.55, tex='B', cap='#cdbf8e')
M_CASE_BASE = S.mat('caseBase', '#3a4048', rough=0.7, cap='#e2574c')
M_CASE_LID = S.mat('caseLid', '#2a2f36', rough=0.65, cap='#e2574c')
M_SCINT = S.mat('scint', '#9fd8ff', rough=0.12, opacity=0.42, cap='#5ab4f0')
M_FOAM = S.mat('foam', '#7b828a', rough=0.95, cap='#9aa0a7')
M_PAD = S.mat('optpad', '#e9f6ff', rough=0.2, opacity=0.55)
M_BRASS = S.mat('brass', '#c9a54e', metal=0.85, rough=0.35)
M_STEEL = S.mat('steel', '#b7bcc2', metal=0.9, rough=0.32)
M_BLACK = S.mat('black', '#18191b', rough=0.55)
M_RUBBER = S.mat('rubber', '#202226', rough=0.95)
M_NANO = S.mat('nanoPcb', '#0e7c86', rough=0.5)
M_CAN = S.mat('can', '#c7ccd1', metal=0.9, rough=0.28)
M_GOLD = S.mat('gold', '#d6b25c', metal=0.9, rough=0.3)
M_WHITE = S.mat('white', '#eceae4', rough=0.5)
M_SIPM_DIE = S.mat('sipmDie', '#22305c', metal=0.3, rough=0.25)
M_SIPM_PKG = S.mat('sipmPkg', '#d8cfb8', rough=0.5)
M_RESIN = S.mat('resin', '#f4f1e6', rough=0.1, opacity=0.18)

glb_mat = {}


def kicad_mat(j, i):
    if i not in glb_mat:
        m = j['materials'][i] if i >= 0 else {}
        pbr = m.get('pbrMetallicRoughness', {})
        c = pbr.get('baseColorFactor', [0.6, 0.6, 0.6, 1])
        glb_mat[i] = S.mat('k%d' % i, hexcol(lin2srgb(c[:3])), metal=pbr.get('metallicFactor', 0.0),
                           rough=pbr.get('roughnessFactor', 0.6), opacity=float(c[3]))
    return glb_mat[i]


def RY(deg):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


RX180 = np.diag([1.0, -1.0, -1.0])
SIPM_SHIFT = np.array([SIPM_DX, SIPM_DZ, SIPM_DY])

INFO = {
    'U3': 'Arduino Nano ESP32（ESP32-S3）。USB-C／BLE。B面の 15 ピン ソケット×2 に差し込み',
    'SiPM1': 'onsemi MICROFC-60035-SMT（6 mm 角 SiPM・35 µm セル）。モデルは寸法から作成',
    'J1': 'SiPM基板側 2×3 SMT ピンヘッダ（HV・GND・SiPM 信号）',
    'J2': 'メイン基板側 2×3 ソケット。J1 と嵌合して SiPM 基板を 10 mm 上に支える',
    'J3': '3.5 mm 4極ジャック：出力（ANA_EXT アナログ＋コインシデンス）',
    'J5': '3.5 mm 4極ジャック：外部検出器 CH1 入力（ANA_IN1／DIG_IN1）',
    'J6': '3.5 mm 4極ジャック：外部検出器 CH2 入力（ANA_IN2／DIG_IN2）',
    'J7': '3.5 mm 4極ジャック：外部検出器 CH3 入力（ANA_IN3／DIG_IN3）',
    'J8': 'microSD ソケット（Hirose DM3AT）。カードは −X 側の壁から挿入',
    'J9': 'U.FL（FAST 出力）。SiPM 基板の裏面',
    'J11': '振動モータ用 JST XH 2 ピン',
    'OLED1': 'SSD1306 0.96" OLED（I²C）。直角ソケットで基板端に垂直に立つ',
    'RESET1': 'リセットスイッチ TL1105（長軸）。軸先がケース +X 面に出る',
    'LED1': '3 mm LED（垂直実装）',
    'BZ1': '圧電ブザー CPT-1117-83',
    'U1': 'LT3461 昇圧 DC/DC（SiPM バイアス）',
    'U2': 'LT1807 デュアル OP アンプ（主アンプ・ピークホールド）',
    'U4': 'BME280 温度・湿度・気圧センサ',
    'U5': 'LTC6752 高速コンパレータ（トリガ）',
    'U6': 'MCP4728 4ch DAC（閾値・HV 設定）',
    'U7': 'MCP6001R バッファ（アナログ出力）',
    'U8': '74LVC1G17 シュミットバッファ（デジタル入力）',
    'U9': '74LVC1G17 シュミットバッファ（デジタル入力）',
    'U10': '74LVC1G17 シュミットバッファ（デジタル入力）',
    'R10': 'ゲイントリマ 3362P 10 kΩ（B面）。ケース底の穴から調整',
    'Q1': '2N7002（ピークホールド リセット）',
    'Q2': 'AO3400A（振動モータ駆動）',
    'L1': '47 µH（昇圧用インダクタ）',
}


def load_kicad(j, prims):
    parts = {}
    for p in prims:
        name, node = p['top'] if isinstance(p['top'], tuple) else (p['top'], -1)
        V = p['V'] * 1000.0
        if node == 99:                       # classic Nano model -> replaced by a Nano ESP32 model
            continue
        if node == 152:                      # KiCad header model sits 0.26 mm off the pad row
            V = V + np.array([0, 0, 39.0 - 38.74])
        if name and name.startswith('=>') and node == 228:
            parts.setdefault('PCB', []).append((p, V))
            continue
        parts.setdefault(name, []).append((p, V))
    return parts


def build_boards(entries):
    """Split the panel body into the main board (x<104) and the SiPM board (x>106)."""
    main_c, sipm_c = collections.defaultdict(list), collections.defaultdict(list)

    def classify(V, F):
        tri = V[F]
        n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        return n[:, 1]

    for p, V in entries:
        F = p['F']
        for which, cut, normal, store in (('main', 104.0005, [-1, 0, 0], main_c),
                                         ('sipm', 105.9995, [1, 0, 0], sipm_c)):
            if which == 'main' and V[:, 0].min() > cut: continue
            if which == 'sipm' and V[:, 0].max() < cut: continue
            Vv, Ff = V, F
            if (which == 'main' and V[:, 0].max() > cut) or (which == 'sipm' and V[:, 0].min() < cut):
                Vv, Ff = trimesh.intersections.slice_faces_plane(V, F, plane_normal=np.array(normal, float),
                                                                plane_origin=np.array([cut, 0, 0], float))[:2]
            if len(Ff) == 0: continue
            Vv, Ff = np.asarray(Vv), np.asarray(Ff)
            ny = classify(Vv, Ff)
            for sel, key in ((ny > 0.9, 'F'), (ny < -0.9, 'B'), (np.abs(ny) <= 0.9, 'E')):
                if sel.any():
                    store[key].append((Vv, Ff[sel]))
    # close the side walls where the break-away tabs were cut
    for store, x in ((main_c, 104.0005), (sipm_c, 105.9995)):
        for y0, y1 in ((36.0, 38.1), (74.0, 76.0)):
            Vq = np.array([[x, 0, y0], [x, 0, y1], [x, BOARD_T, y1], [x, BOARD_T, y0]])
            store['E'].append((Vq, np.array([[0, 1, 2], [0, 2, 3]])))
    out = {}
    for name, store in (('main', main_c), ('sipm', sipm_c)):
        res = {}
        for key, lst in store.items():
            Vs, Fs, off = [], [], 0
            for Vv, Ff in lst:
                used = np.unique(Ff)
                remap = -np.ones(len(Vv), np.int64); remap[used] = np.arange(len(used))
                Vs.append(Vv[used]); Fs.append(remap[Ff] + off); off += len(used)
            res[key] = (np.vstack(Vs), np.vstack(Fs))
        out[name] = res
    return out


def board_uv(V):
    return np.stack([(V[:, 0] - 41.0) / 105.0, 1.0 - (V[:, 2] - 34.0) / 67.0], axis=1)


# ----------------------------------------------------------------------------- procedural parts
def add_man(p, mat, m, shift=None):
    V, F = man_to_glb(m)
    if shift is not None:
        V = V + shift
    Scene.add(p, mat, V, F)


def hexprism(cx, cy, z0, z1, af):
    r = af / math.sqrt(3)
    return Manifold.cylinder(z1 - z0, r, r, 6).rotate([0, 0, 30]).translate([cx, -cy, z0])


def pan_screw(cx, cy, z0, d=3.8, k=1.3, drive=0.5, down=False):
    """Pan-head screw head (cross recess) sitting on z0, facing up (or down)."""
    head = Manifold.cylinder(k * 0.75, d / 2, d / 2, 40) + \
        Manifold.cylinder(k * 0.25, d / 2, d / 2 * 0.82, 40).translate([0, 0, k * 0.75])
    w = d * 0.12; L = d * 0.62
    cross = Manifold.cube([L, w, k], True) + Manifold.cube([w, L, k], True)
    head = head - cross.translate([0, 0, k + k / 2 - drive])
    if down:
        head = head.mirror([0, 0, 1])
    return head.translate([cx, -cy, z0])


def build_nano(p):
    """Arduino Nano ESP32 (ABX00083), simplified. Component side faces -h."""
    zt = -(0.085 + 8.5 + 2.5)          # pin-side face (male header spacer on top of the socket)
    zb = zt - 1.6
    x0, x1, y0, y1 = 41.07, 84.25, 37.73, 55.51
    pcb = box(x0, x1, y0, y1, zb, zt)
    for hx in (42.35, 82.97):
        for hy in (38.95, 54.29):
            pcb = pcb - cyl(hx, hy, zb - 1, zt + 1, 0.8, seg=24)
    add_man(p, M_NANO, pcb)
    # male header spacers + pin tails
    pins = []
    for row in (39.0, 54.24):
        add_man(p, M_BLACK, box(43.61, 81.71, row - 1.27, row + 1.27, zt, -8.585))
        for k in range(15):
            x = 44.88 + 2.54 * k
            pins.append(box(x - 0.32, x + 0.32, row - 0.32, row + 0.32, zb - 1.5, zt))
    add_man(p, M_GOLD, union(pins))
    # USB-C receptacle (front face ~0.6 mm past the board edge)
    ux0, ux1, uz0, uz1 = 39.8, 47.15, zb - 3.26, zb
    sh = xslot(42.15, 51.09, uz0, uz1, 1.3, ux0, ux1)
    sh = sh - xslot(42.45, 50.79, uz0 + 0.3, uz1 - 0.3, 1.0, ux0 - 1, ux1 - 0.6)
    add_man(p, M_CAN, sh)
    add_man(p, M_BLACK, box(ux0 + 0.6, ux1 - 0.8, 43.3, 49.94, uz0 + 1.35, uz1 - 1.35))
    # u-blox NORA-W106 module (shield can) + antenna end
    add_man(p, M_CAN, box(60.6, 74.9, 41.42, 51.82, zb - 1.9, zb))
    add_man(p, M_BLACK, box(76.5, 80.5, 44.6, 48.6, zb - 0.5, zb))
    # regulator, RGB LED, reset button, small passives
    add_man(p, M_BLACK, box(50.0, 53.0, 44.0, 47.0, zb - 0.9, zb))
    add_man(p, M_WHITE, box(49.2, 50.8, 50.2, 51.8, zb - 0.6, zb))
    add_man(p, M_CAN, box(53.6, 56.6, 50.4, 53.0, zb - 0.9, zb))
    add_man(p, M_BLACK, cyl(55.1, 51.7, zb - 1.3, zb - 0.9, 0.7))
    sm = []
    for (x, y) in ((55.5, 42.0), (57.0, 42.0), (58.5, 42.0), (55.5, 47.5), (57.0, 47.5), (48.0, 41.0), (48.0, 53.0)):
        sm.append(box(x - 0.5, x + 0.5, y - 0.25, y + 0.25, zb - 0.45, zb))
    add_man(p, S.mat('smd', '#8a7b5f', rough=0.6), union(sm))


def build_sipm(p):
    cx, cy, z0 = SC_CX, SC_CY, SIPM_TOP
    add_man(p, M_SIPM_PKG, box(cx - 3.5, cx + 3.5, cy - 3.5, cy + 3.5, z0, z0 + 0.35))
    add_man(p, M_SIPM_DIE, box(cx - 3.07, cx + 3.07, cy - 3.07, cy + 3.07, z0 + 0.35, z0 + 0.45))
    add_man(p, M_RESIN, box(cx - 3.5, cx + 3.5, cy - 3.5, cy + 3.5, z0 + 0.35, z0 + SIPM_PKG))


# ----------------------------------------------------------------------------- main
def main():
    j, prims = glbio.flatten(os.path.join(WORK, 'cosmic-ray-detector.glb'))
    kparts = load_kicad(j, prims)

    # ---- boards
    boards = build_boards(kparts.pop('PCB'))
    for bname, pid, label, grp in (('main', 'PCB_MAIN', 'メイン基板（63 × 67 mm）', 'main'),
                                   ('sipm', 'PCB_SIPM', 'SiPM 基板（40 × 40 mm）', 'sipm')):
        p = S.part(pid, label, grp, '1.6 mm FR4・2 層。パネルのブリッジで切り離して使う', board=bname)
        res = boards[bname]
        shift = SIPM_SHIFT if bname == 'sipm' else np.zeros(3)
        for key, mat in (('F', M_PCBF), ('B', M_PCBB), ('E', M_FR4)):
            if key in res:
                V, F = res[key]
                Scene.add(p, mat, V + shift, F, uv=board_uv(V) if key in 'FB' else None)

    # ---- KiCad components
    d3 = None
    for ref, lst in kparts.items():
        fp = FP.get(ref)
        on_sipm = fp is not None and fp['x'] > 105
        grp = 'sipm' if on_sipm else ('nano' if ref == 'U3' else 'main')
        side = 'B面' if fp and fp['layer'] == 'B.Cu' else 'F面'
        title = ref if not fp else '%s  %s' % (ref, fp['value'])
        info = INFO.get(ref, '%s（%s）' % (fp['lib'].split(':')[-1], side) if fp else '')
        if ref == 'U3':
            title = 'U3  ピンソケット 1×15 ×2'
            info = 'Arduino Nano ESP32 を差し込む 2.54 mm ソケット（高さ 8.5 mm）'
        p = S.part(ref + ('_SOCK' if ref == 'U3' else ''), title, grp, info)
        for pr, V in lst:
            Scene.add(p, kicad_mat(j, pr['mat']), V + (SIPM_SHIFT if on_sipm else 0), pr['F'])
        if ref == 'D3':
            d3 = lst
    # ---- D4..D7: same footprint as D3, no 3D model assigned -> reuse D3's mesh on the B side
    f3 = FP['D3']; t3 = np.array([f3['x'], TOP_SEAT, f3['y']])
    for ref in ('D4', 'D5', 'D6', 'D7'):
        f = FP[ref]
        R = RY(f['rot']) @ RX180 @ RY(f3['rot']).T
        t = np.array([f['x'], BOT_SEAT, f['y']])
        p = S.part(ref, '%s  %s' % (ref, f['value']),
                   'main', 'BAT54S 保護ダイオード（B面）。KiCad に 3D モデル未割当のため D3 のモデルを流用')
        for pr, V in d3:
            Vn = (R @ (V - t3).T).T + t
            Scene.add(p, kicad_mat(j, pr['mat']), Vn, pr['F'])

    # ---- procedural: Nano ESP32, SiPM, hardware, scintillator stack
    p = S.part('U3', 'U3  Arduino Nano ESP32', 'nano', INFO['U3'] + '。モデルは外形寸法から作成（簡略）')
    build_nano(p)
    p = S.part('SiPM1', 'SiPM1  MICROFC-60035-SMT', 'sipm', INFO['SiPM1'])
    build_sipm(p)

    p = S.part('STANDOFF', 'M2×10 六角スペーサ（オス−メス）×2', 'main',
               'オス側をメイン基板→ベースのインサートへ、メス側に SiPM 基板を M2×4 で固定')
    for x, y in ((90, 54), (90, 84)):
        add_man(p, M_BRASS, hexprism(x, y, 1.6, SIPM_DZ, 4.0) - cyl(x, y, SIPM_DZ - 4, SIPM_DZ + 1, 1.0, seg=20))
    p = S.part('SCREW_M2', 'M2 なべ小ねじ', 'main', 'メイン基板 M2×5 ×3（ベースのインサートへ）、SiPM 基板 M2×4 ×2')
    for x, y in ((91, 39), (91, 96), (62.5, 63)):
        add_man(p, M_STEEL, pan_screw(x, y, 1.6))
    p2 = S.part('SCREW_M2S', 'M2×4 なべ小ねじ ×2（SiPM 基板）', 'sipm', 'ねじ頭の高さ 1.3 mm → シンチレータとは 0.8 mm のすき間')
    for x, y in ((90, 54), (90, 84)):
        add_man(p2, M_STEEL, pan_screw(x, y, SIPM_DZ + BOARD_T + 0.085))

    p = S.part('OPTPAD', '光学シリコンパッド 8×8×1.5 mm', 'pad',
               'SiPM とシンチレータを光学結合（EJ-560 など）。M2 ねじ頭を逃がす厚み')
    add_man(p, M_PAD, box(SC_CX - 4, SC_CX + 4, SC_CY - 4, SC_CY + 4, SIPM_TOP + SIPM_PKG, SC_Z0))
    p = S.part('PADS4', '支えパッド Φ5 ×4（EVA）', 'pad', 'SiPM 基板の空き穴（30 mm ピッチ）の位置でシンチレータの傾きを止める')
    for x, y in ((65, 54), (95, 54), (65, 84), (95, 84)):
        add_man(p, M_FOAM, cyl(x, y, SIPM_TOP, SC_Z0, 2.5, seg=32))
    p = S.part('SCINT', 'プラスチックシンチレータ 50×50×10 mm', 'scint',
               '反射材（ESR/テフロン）＋黒テープで遮光して使う。図では透明表示')
    add_man(p, M_SCINT, box(SC_CX - 25, SC_CX + 25, SC_CY - 25, SC_CY + 25, SC_Z0, SC_Z1))
    p = S.part('FOAM', '押さえフォーム 50×50×4 mm', 'foam', 'カバーの天井とシンチレータの間で約 0.35 mm つぶれ、光学結合を保つ')
    add_man(p, M_FOAM, box(SC_CX - 24.9, SC_CX + 24.9, SC_CY - 24.9, SC_CY + 24.9, SC_Z1, ZC))

    # ---- case
    base, lid = build_case()
    p = S.part('CASE_BASE', 'ケース ベース（トレー）', 'base', 'PETG/ABS 黒・肉厚 2 mm。メイン基板を 5 本のボスで受ける')
    add_man(p, M_CASE_BASE, base)
    p = S.part('CASE_LID', 'ケース カバー', 'lid', 'PETG/ABS 黒・肉厚 2 mm。天井から印刷（逆さ置き）')
    add_man(p, M_CASE_LID, lid)
    p = S.part('SCREW_M3', 'M3×20 なべ小ねじ ×4', 'basehw', '底から四隅の柱を通し、カバー側の M3 インサートへ')
    for x, y in POSTS:
        add_man(p, M_STEEL, pan_screw(x, y, ZB + 4.0, d=5.5, k=2.1, down=True))
    p = S.part('FEET', 'ゴム足 Φ10 ×4', 'basehw', '底面の座ぐり（深さ 0.6 mm）に貼る')
    for x, y in FEET:
        add_man(p, M_RUBBER, cyl(x, y, ZB - 2.0, ZB + 0.6, 5.0, seg=40))

    # ---- STL for printing
    os.makedirs(CASE_DIR, exist_ok=True)
    for name, m, flip in (('base', base, False), ('lid', lid, True)):
        V, F = man_to_print(m, flip)
        write_stl(os.path.join(CASE_DIR, 'cosmic-ray-detector-v2.1-case-%s.stl' % name), V, F)
    write_report(base, lid)
    return base, lid


def write_report(base, lid):
    rep = {}
    for nm, m in (('base', base), ('lid', lid)):
        bb = m.bounding_box()
        rep[nm] = dict(bbox=[round(v, 2) for v in bb], volume_cm3=round(m.volume() / 1000, 2),
                       tris=m.num_tri(), genus=m.genus())
    json.dump(rep, open(os.path.join(WORK, 'case_report.json'), 'w'), indent=1)
    print('case: base %.2f cm3 / lid %.2f cm3' % (rep['base']['volume_cm3'], rep['lid']['volume_cm3']))


if __name__ == '__main__':
    main()
    print('parts', len(S.parts), 'materials', len(S.mats))
