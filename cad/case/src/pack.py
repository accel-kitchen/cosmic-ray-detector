"""Pack the assembled scene into a compact gzip+base64 blob and render cad.html.

Regenerate everything (STL + cad.html) after changing the board or the case parameters:
  1. Export from KiCad 9 into cad/case/src/work/ (from the project root):
       kicad-cli pcb export glb -o cad/case/src/work/cosmic-ray-detector.glb cosmic-ray-detector.kicad_pcb
       kicad-cli pcb export svg --layers F.Cu    -o cad/case/src/work/svg_fcu/cosmic-ray-detector.svg   cosmic-ray-detector.kicad_pcb
       (same for F.Mask -> svg_fmask, F.SilkS -> svg_fsilk, B.Cu -> svg_bcu, B.Mask -> svg_bmask, B.SilkS -> svg_bsilk)
  2. python cad/case/src/pack.py          (needs numpy, trimesh, manifold3d)
  3. optional: python cad/case/src/check_fit.py   (interference / assembly-order checks)
"""
import json, struct, gzip, base64, os, collections
import numpy as np
import build_cad as B
import prep_svg  # noqa: F401  (writes work/svg_layers.json)

HERE = B.HERE
OUT_HTML = os.path.join(B.PROJ, 'cad.html')

B.main()
S = B.S
base_m, lid_m = B.build_case()

# viewer origin: centre of the case body
CX = (B.OX0 + B.OX1) / 2
CY = (B.OY0 + B.OY1) / 2
CZ = (B.ZB + B.ZT) / 2
ORIGIN = np.array([CX, CZ, CY])


def weld(V, F, uv=None):
    key = np.round(V * 2e3).astype(np.int64)
    if uv is not None:
        key = np.hstack([key, np.round(uv * 1e5).astype(np.int64)])
    uq, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    inv = inv.ravel()
    Fw = inv[F]
    keep = (Fw[:, 0] != Fw[:, 1]) & (Fw[:, 1] != Fw[:, 2]) & (Fw[:, 0] != Fw[:, 2])
    return V[first], Fw[keep], (None if uv is None else uv[first])


blob = bytearray()


def put(arr):
    global blob
    while len(blob) % 4:
        blob += b'\0'
    off = len(blob)
    blob += arr.tobytes()
    return off


parts_out = []
tot_tri = 0
for p in S.parts:
    bym = collections.OrderedDict()
    for c in p['chunks']:
        bym.setdefault(c['mat'], []).append(c)
    chunks = []
    for mat, lst in bym.items():
        Vs, Fs, UVs, off = [], [], [], 0
        has_uv = all(c['uv'] is not None for c in lst)
        for c in lst:
            Vs.append(c['V']); Fs.append(c['F'] + off); off += len(c['V'])
            if has_uv:
                UVs.append(c['uv'])
        V = np.vstack(Vs) - ORIGIN
        F = np.vstack(Fs)
        uv = np.vstack(UVs) if has_uv else None
        V, F, uv = weld(V, F, uv)
        if len(F) == 0:
            continue
        bmin, bmax = V.min(0), V.max(0)
        span = np.maximum(bmax - bmin, 1e-6)
        q = np.round((V - bmin) / span * 65535).astype(np.uint16)
        it = 16 if len(V) <= 65535 else 32
        ch = dict(m=mat, n=len(V), c=int(F.size), it=it,
                  bmin=[round(float(x), 4) for x in bmin], bmax=[round(float(x), 4) for x in bmax])
        ch['o'] = put(q.reshape(-1))
        ch['io'] = put(F.astype(np.uint16 if it == 16 else np.uint32).reshape(-1))
        if uv is not None:
            ch['uo'] = put(np.round(np.clip(uv, 0, 1) * 65535).astype(np.uint16).reshape(-1))
        tot_tri += len(F)
        chunks.append(ch)
    parts_out.append(dict(id=p['id'], name=p['name'], group=p['group'], info=p['info'], chunks=chunks))


def v(kx, ky, h):
    return [round(kx - CX, 2), round(h - CZ, 2), round(ky - CY, 2)]


# annotation anchors (viewer coords) + outward normal + owning group
ANN = [
    dict(t='USB-C（Nano ESP32）', p=v(B.OX0, 46.62, -14.3), n=[-1, 0, 0], g='base'),
    dict(t='microSD', p=v(B.OX0, 90.3, -1.6), n=[-1, 0, 0], g='lid'),
    dict(t='SMA ノックアウト（FAST 出力・任意）', p=v(B.OX0, B.SMA['y'], B.SMA['z']), n=[-1, 0, 0], g='lid'),
    dict(t='J3 出力', p=v(B.JACK_X[0], B.OY1, B.JACK_Z), n=[0, 0, 1], g='lid'),
    dict(t='J5 CH1', p=v(B.JACK_X[1], B.OY1, B.JACK_Z), n=[0, 0, 1], g='lid', lift=44),
    dict(t='J6 CH2', p=v(B.JACK_X[2], B.OY1, B.JACK_Z), n=[0, 0, 1], g='lid'),
    dict(t='J7 CH3', p=v(B.JACK_X[3], B.OY1, B.JACK_Z), n=[0, 0, 1], g='lid', lift=44),
    dict(t='OLED 窓', p=v(B.OX1, 70.2, 21.5), n=[1, 0, 0], g='lid'),
    dict(t='リセット', p=v(B.OX1 + 0.3, B.RESET['y'], B.RESET['z']), n=[1, 0, 0], g='lid', lift=34),
    dict(t='LED 窓', p=v(B.OX1, B.LED['y'], B.LED['z']), n=[1, 0, 0], g='lid'),
    dict(t='通気スリット', p=v(70.25, B.OY0, 10.5), n=[0, 0, -1], g='lid'),
    dict(t='検出エリア（50 mm 角）', p=v(B.SC_CX, B.SC_CY - 26, B.ZT), n=[0, 1, 0], g='lid'),
    dict(t='R10 ゲイン調整穴', p=v(B.TRIM[0], B.TRIM[1], B.ZB), n=[0, -1, 0], g='base'),
    dict(t='床スリット', p=v(61.0, 46.5, B.ZB), n=[0, -1, 0], g='base'),
    dict(t='M3 ねじ（底から）', p=v(B.POSTS[0][0], B.POSTS[0][1], B.ZB), n=[0, -1, 0], g='base'),
]

svg = json.load(open(os.path.join(B.WORK, 'svg_layers.json')))
rep = json.load(open(os.path.join(B.WORK, 'case_report.json')))
meta = dict(mats=S.mats, parts=parts_out, svg=svg, ann=ANN,
            board=dict(x0=41, y0=34, w=105, h=67),
            caseVolume=dict(base=rep['base']['volume_cm3'], lid=rep['lid']['volume_cm3']),
            origin=[CX, CY, CZ])
js = json.dumps(meta, ensure_ascii=False, separators=(',', ':')).encode('utf-8')
head = b'CRD1' + struct.pack('<I', len(js)) + js
while len(head) % 4:
    head += b' '
raw = head + bytes(blob)
gz = gzip.compress(raw, 9)
b64 = base64.b64encode(gz).decode('ascii')
print('triangles', tot_tri, 'raw', len(raw), 'gz', len(gz), 'b64', len(b64))


# ----------------------------------------------------------------------------- stack-up SVG (section y = 69)
def stack_svg():
    sx, x0, z0 = 6.4, 28.0, 34.0
    X = lambda kx: (kx - x0) * sx
    Z = lambda h: (z0 - h) * sx
    W, H = X(149.0), Z(-25.0)
    out = ['<svg class="stack" viewBox="0 0 %.0f %.0f" role="img" aria-label="y=69 mm での断面図">' % (W, H)]

    def rect(kx0, kx1, h0, h1, cls, extra=''):
        out.append('<rect class="%s" x="%.1f" y="%.1f" width="%.1f" height="%.1f" %s/>' %
                   (cls, X(kx0), Z(h1), (kx1 - kx0) * sx, (h1 - h0) * sx, extra))

    def text(kx, h, s, cls='lb', anchor='start'):
        out.append('<text class="%s" x="%.1f" y="%.1f" text-anchor="%s">%s</text>' % (cls, X(kx), Z(h), anchor, s))

    def line(a, b, c, d, cls='ld'):
        out.append('<line class="%s" x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f"/>' % (cls, X(a), Z(b), X(c), Z(d)))

    # hidden items behind the plane (dashed)
    rect(39.8, 84.25, -15.95, -11.1, 'hid')
    text(48.0, -17.6, 'Nano ESP32（奥・破線）', 'lb sm')
    rect(43.1, 81.7, -8.6, 0, 'hid')
    rect(88.0, 92.0, 1.6, 11.6, 'hid')
    # base
    rect(B.OX0, B.OX1, B.ZB, B.ZF, 'cb')
    rect(B.OX0, B.IX0, B.ZB, B.ZS, 'cb'); rect(B.IX1, B.OX1, B.ZB, B.ZS, 'cb')
    rect(B.IX0, B.IX0 + 1.4, B.ZS - 3.0, B.ZS, 'cb'); rect(B.IX1 - 1.4, B.IX1, B.ZS - 3.0, B.ZS, 'cb')
    rect(B.IX0 + 0.2, B.IX0 + 1.4, B.ZS, B.ZS + 2.2, 'cb'); rect(B.IX1 - 1.4, B.IX1 - 0.2, B.ZS, B.ZS + 2.2, 'cb')
    # lid
    rect(B.OX0, B.IX0, B.ZS, B.ZT, 'cl'); rect(B.IX1, B.OX1, B.ZS, B.ZT, 'cl')
    rect(B.OX0, B.OX1, B.ZC, B.ZT, 'cl')
    rect(B.SC_CX - 26.2, B.SC_CX - 25.5, 23.5, B.ZC, 'cl'); rect(B.SC_CX + 25.5, B.SC_CX + 26.2, 23.5, B.ZC, 'cl')
    rect(109.6, 110.6, 23.0, B.ZC, 'cl')
    # boards and parts
    rect(58.5, 65.5, -4.96, 0, 'pt')
    rect(41.0, 104.0, 0, 1.6, 'pcb')
    rect(67.3, 72.4, 1.6, 7.82, 'pt'); rect(66.1, 73.1, 7.96, 10.25, 'pt')
    rect(60.0, 100.0, B.SIPM_DZ, B.SIPM_DZ + 1.6, 'pcb')
    rect(76.5, 83.5, B.SIPM_TOP, B.SIPM_TOP + B.SIPM_PKG, 'sipm')
    rect(76.0, 84.0, B.SIPM_TOP + B.SIPM_PKG, B.SC_Z0, 'pad')
    rect(55.0, 105.0, B.SC_Z0, B.SC_Z1, 'sc')
    rect(55.1, 104.9, B.SC_Z1, B.ZC, 'fm')
    rect(110.9, 112.4, 1.49, 27.7, 'oled'); rect(112.4, 114.2, 5.99, 22.99, 'glass')
    rect(102.4, 108.0, 1.49, 4.03, 'pt')
    # labels
    text(80.0, 19.6, 'シンチレータ 50×50×10', 'lb c', 'middle')
    text(80.0, 26.4, '押さえフォーム', 'lb sm c', 'middle')
    text(61.0, 13.7, 'SiPM 基板', 'lb sm')
    text(44.0, 2.4, 'メイン基板', 'lb sm')
    text(69.85, 4.0, 'J2', 'lb sm c', 'middle')
    text(62.0, -2.8, 'R10', 'lb sm c', 'middle')
    text(90.0, 7.0, 'M2×10', 'lb sm c', 'middle')
    # dimension ladder on the right
    xs = 126.5
    ladder = ((B.ZT, '+31.0 天面'), (B.ZC, '+29.0 天井'), (27.7, '+27.7 OLED 上端'), (B.SC_Z1, '+25.35 シンチ上面'),
              (B.SC_Z0, '+15.35 シンチ下面'), (B.SIPM_DZ, '+11.6 SiPM 基板下面'), (0.0, '0 メイン基板下面'),
              (B.ZS, '−3.0 分割面'), (-15.95, '−15.9 USB-C 下端'), (B.ZF, '−19.5 床'), (B.ZB, '−21.5 底面'))
    ty, prev = [], None
    for h, s in ladder:                       # push labels down so they never overlap (min 1.9 mm)
        t = h if prev is None else min(h, prev - 1.9)
        ty.append(t); prev = t
    for (h, s), t in zip(ladder, ty):
        out.append('<polyline class="lg" fill="none" points="%.1f,%.1f %.1f,%.1f %.1f,%.1f"/>' %
                   (X(B.OX1 + 0.5), Z(h), X(xs - 2.0), Z(h), X(xs - 0.4), Z(t)))
        text(xs, t - 0.45, s, 'lb sm')
    text(B.SC_CX, B.ZT + 1.2, '断面 y = 69 mm（SiPM 中心）を +Y 側（ジャック側）から見る　単位 mm', 'lb sm', 'middle')
    out.append('</svg>')
    return '\n'.join(out)


tpl = open(os.path.join(HERE, 'cad_template.html'), encoding='utf-8').read()
html = tpl.replace('__PACK__', b64).replace('<!--__STACKSVG__-->', stack_svg())
html = html.replace('__TRIS__', '{:,}'.format(tot_tri)).replace('__BASEVOL__', str(rep['base']['volume_cm3'])) \
           .replace('__LIDVOL__', str(rep['lid']['volume_cm3']))            .replace('__NPARTS__', str(len(parts_out)))
open(OUT_HTML, 'w', encoding='utf-8').write(html)
print('wrote', OUT_HTML, len(html))
