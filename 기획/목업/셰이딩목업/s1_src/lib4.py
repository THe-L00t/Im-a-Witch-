# 공용: 색, 툰 재질, 고속 메시 빌더(UV 포함), 평면 기관 템플릿(CDT), 무대/카메라
import bpy, math, random, os, time
import numpy as np
from mathutils import Vector, Matrix, Euler, geometry as mg

def lin(h):
    h = h.lstrip('#'); c = [int(h[i:i+2], 16) / 255 for i in (0, 2, 4)]
    return [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c]
def C(h): return (*lin(h), 1.0)
def L3(h): return np.array(lin(h))

SHADE = (0.56, 0.53, 0.78, 1); LIT = (1.07, 1.0, 0.90, 1); AOT = (0.42, 0.38, 0.58, 1)
class G:
    def __init__(s, nt): s.N = nt.nodes; s.L = nt.links
    def _in(s, sock, v):
        if v is None: return
        if isinstance(v, (int, float, tuple, list)): sock.default_value = v
        else: s.L.new(v, sock)
    def m(s, op, a, b=None, c=None, clamp=False):
        n = s.N.new('ShaderNodeMath'); n.operation = op; n.use_clamp = clamp
        s._in(n.inputs[0], a)
        if b is not None: s._in(n.inputs[1], b)
        if c is not None: s._in(n.inputs[2], c)
        return n.outputs[0]
    def sep(s, v):
        n = s.N.new('ShaderNodeSeparateXYZ'); s._in(n.inputs[0], v); return n.outputs[0], n.outputs[1], n.outputs[2]
    def comb(s, x, y, z):
        n = s.N.new('ShaderNodeCombineXYZ')
        for i, c in enumerate((x, y, z)): s._in(n.inputs[i], c)
        return n.outputs[0]
    def mixc(s, f, a, b, blend='MIX'):
        n = s.N.new('ShaderNodeMix'); n.data_type = 'RGBA'; n.blend_type = blend
        s._in(n.inputs[0], f); s._in(n.inputs[6], a); s._in(n.inputs[7], b); return n.outputs[2]
    def mul(s, a, b): return s.mixc(1.0, a, b, 'MULTIPLY')
    def ramp(s, f, stops, interp='LINEAR'):
        n = s.N.new('ShaderNodeValToRGB'); n.color_ramp.interpolation = interp; e = n.color_ramp.elements
        e[0].position, e[0].color = stops[0][0], C(stops[0][1]); e[1].position, e[1].color = stops[1][0], C(stops[1][1])
        for p, c in stops[2:]: e.new(p).color = C(c)
        s._in(n.inputs[0], f); return n.outputs[0]
    def noise(s, vec, scale, detail=4.0):
        n = s.N.new('ShaderNodeTexNoise'); s._in(n.inputs['Vector'], vec); n.inputs['Scale'].default_value = scale
        n.inputs['Detail'].default_value = detail; return n.outputs['Fac']
    def attr(s, name, kind='GEOMETRY', out='Color'):
        n = s.N.new('ShaderNodeAttribute'); n.attribute_type = kind; n.attribute_name = name; return n.outputs[out]

# ---- 셰이딩 v1 (애니풍) ----
# 1 명암 2단: 빛 경계 TH ± EDGE/2 에서 끊음, 면 안은 평탄(램버트 곱 없음)
# 2 그늘색: 재질별 tint 곱 + 채도 올림(어둡게가 아니라 '그늘 색')
# 3 법선: up>0 이면 조명용 법선을 위쪽으로 섞음(풀밭·낙엽 = 큰 색 덩어리)
# 4 AO: 연속 감쇠 없이 임계 띠(맞닿는 곳만 깊은 그늘색)
# 5 림: 빛 받는 쪽 가장자리에 밝은 테두리
TH = 0.40; EDGE = 0.03; LIFT = 0.05
TINT = dict(
    cool=(0.50, 0.52, 0.82), green=(0.40, 0.58, 0.80), earth=(0.66, 0.50, 0.72), bark=(0.62, 0.58, 0.74),
    stone=(0.58, 0.56, 0.82), warm=(0.95, 0.64, 0.70), white=(0.62, 0.64, 0.86), water=(0.62, 0.70, 0.90))
RIMC = (1.0, 0.86, 0.62, 1)
def toon(name, base_fn, soft=None, clip=None, ao=0.9, aostr=1.0, tint='cool', up=0.0, rim=0.35, sat=1.18, aoband=(0.42, 0.52), spec=None):
    m = bpy.data.materials.new(name); m.use_nodes = True; g = G(m.node_tree)
    for n in list(g.N): g.N.remove(n)
    out = g.N.new('ShaderNodeOutputMaterial'); geo = g.N.new('ShaderNodeNewGeometry')
    base = base_fn(g, geo)
    dif = g.N.new('ShaderNodeBsdfDiffuse')
    nrm = geo.outputs['Normal']
    if up > 0:
        vm = g.N.new('ShaderNodeVectorMath'); vm.operation = 'SCALE'; g.L.new(nrm, vm.inputs[0]); vm.inputs['Scale'].default_value = 1 - up
        va = g.N.new('ShaderNodeVectorMath'); va.operation = 'ADD'; g.L.new(vm.outputs[0], va.inputs[0]); va.inputs[1].default_value = (0, 0, up)
        vn = g.N.new('ShaderNodeVectorMath'); vn.operation = 'NORMALIZE'; g.L.new(va.outputs[0], vn.inputs[0])
        g.L.new(vn.outputs[0], dif.inputs['Normal'])
    s2r = g.N.new('ShaderNodeShaderToRGB'); g.L.new(dif.outputs[0], s2r.inputs[0])
    bw = g.N.new('ShaderNodeRGBToBW'); g.L.new(s2r.outputs[0], bw.inputs[0])
    r = g.N.new('ShaderNodeValToRGB'); e = r.color_ramp.elements
    e[0].position, e[0].color = TH - EDGE / 2, (0, 0, 0, 1); e[1].position, e[1].color = TH + EDGE / 2, (1, 1, 1, 1)
    g.L.new(bw.outputs[0], r.inputs[0]); lit = r.outputs[0]
    tc = TINT[tint] if isinstance(tint, str) else tint
    hs = g.N.new('ShaderNodeHueSaturation'); hs.inputs['Saturation'].default_value = sat
    g.L.new(g.mul(base, (*tc, 1)), hs.inputs['Color']); shade = hs.outputs['Color']
    # 그늘 바닥값: 기본색의 색상만(명도 1로) × tint × LIFT 를 더함 → 검게 죽지 않고 제 색 유지
    sp = g.N.new('ShaderNodeSeparateColor'); sp.mode = 'HSV'; g.L.new(base, sp.inputs[0]) if not isinstance(base, tuple) else None
    if isinstance(base, tuple): sp.inputs[0].default_value = base
    cb = g.N.new('ShaderNodeCombineColor'); cb.mode = 'HSV'; g.L.new(sp.outputs[0], cb.inputs[0])
    g.L.new(sp.outputs[1], cb.inputs[1]); cb.inputs[2].default_value = 1.0
    hue = g.mul(cb.outputs[0], (*[LIFT * c for c in tc], 1))
    shade = g.mixc(1.0, shade, hue, 'ADD')
    col = g.mixc(lit, shade, g.mul(base, LIT))
    if aostr > 0:
        aon = g.N.new('ShaderNodeAmbientOcclusion'); aon.inputs['Distance'].default_value = ao; aon.samples = 16
        band = g.N.new('ShaderNodeValToRGB'); be = band.color_ramp.elements
        be[0].position, be[0].color = aoband[0], (1, 1, 1, 1); be[1].position, be[1].color = aoband[1], (0, 0, 0, 1)
        g.L.new(aon.outputs['AO'], band.inputs[0])
        deep = g.mul(shade, (*[0.45 + 0.45 * c for c in tc], 1))
        col = g.mixc(g.m('MULTIPLY', band.outputs[0], aostr), col, deep)
    if rim > 0:
        lw = g.N.new('ShaderNodeLayerWeight'); lw.inputs['Blend'].default_value = 0.5
        rm = g.N.new('ShaderNodeValToRGB'); re_ = rm.color_ramp.elements
        re_[0].position, re_[0].color = 0.70, (0, 0, 0, 1); re_[1].position, re_[1].color = 0.74, (1, 1, 1, 1)
        g.L.new(lw.outputs['Facing'], rm.inputs[0])
        rmask = g.m('MULTIPLY', g.m('MULTIPLY', rm.outputs[0], lit), rim)
        col = g.mixc(rmask, col, g.mul(base, (1.45, 1.3, 1.05, 1)))
    if spec is not None:   # 딱 끊긴 하이라이트(물 등)
        gl = g.N.new('ShaderNodeBsdfGlossy'); gl.inputs['Roughness'].default_value = spec[0]
        s2 = g.N.new('ShaderNodeShaderToRGB'); g.L.new(gl.outputs[0], s2.inputs[0])
        b2 = g.N.new('ShaderNodeRGBToBW'); g.L.new(s2.outputs[0], b2.inputs[0])
        sm = g.N.new('ShaderNodeValToRGB'); se = sm.color_ramp.elements
        se[0].position, se[0].color = spec[1], (0, 0, 0, 1); se[1].position, se[1].color = spec[1] + 0.02, (1, 1, 1, 1)
        g.L.new(b2.outputs[0], sm.inputs[0])
        col = g.mixc(sm.outputs[0], col, (1.6, 1.55, 1.4, 1))
    em = g.N.new('ShaderNodeEmission'); g.L.new(col, em.inputs['Color'])
    if clip is not None:
        px, py, pz = g.sep(geo.outputs['Position'])
        ins = g.m('MULTIPLY', g.m('LESS_THAN', g.m('ABSOLUTE', px), clip), g.m('LESS_THAN', g.m('ABSOLUTE', py), clip))
        tr = g.N.new('ShaderNodeBsdfTransparent'); ms = g.N.new('ShaderNodeMixShader')
        g.L.new(ins, ms.inputs[0]); g.L.new(tr.outputs[0], ms.inputs[1]); g.L.new(em.outputs[0], ms.inputs[2])
        g.L.new(ms.outputs[0], out.inputs['Surface'])
    else:
        g.L.new(em.outputs[0], out.inputs['Surface'])
    m.use_backface_culling = False
    return m

def b_flat(h): return lambda g, geo: C(h)
def b_attr(g, geo): return g.attr('col')
def b_tex(img, back=('#DCE3B8', 0.45)):
    """UV 텍스처 × 정점색 틴트, 뒷면은 옅은 색으로"""
    def f(g, geo):
        uv = g.N.new('ShaderNodeUVMap'); uv.uv_map = 'UVMap'
        tx = g.N.new('ShaderNodeTexImage'); tx.image = img; tx.interpolation = 'Linear'; tx.extension = 'EXTEND'
        g.L.new(uv.outputs[0], tx.inputs['Vector'])
        c = g.mul(tx.outputs['Color'], g.attr('col'))
        if back:
            c = g.mixc(g.m('MULTIPLY', geo.outputs['Backfacing'], back[1]), c, C(back[0]))
        return c
    return f
def b_noise_s(h1, h2, sc_=3.0, stretch=(1, 1, 1)):
    def f(g, geo):
        tc = g.N.new('ShaderNodeTexCoord'); mp = g.N.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = stretch
        g.L.new(tc.outputs['Object'], mp.inputs['Vector'])
        return g.mixc(g.ramp(g.noise(mp.outputs[0], sc_, 2), [(0.4, '#000000'), (0.65, '#FFFFFF')]), C(h1), C(h2))
    return f
def b_noise(h1, h2, sc_=3.0, stretch=(1, 1, 1)):
    def f(g, geo):
        tc = g.N.new('ShaderNodeTexCoord'); mp = g.N.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = stretch
        g.L.new(tc.outputs['Object'], mp.inputs['Vector'])
        # 7 질감 단순화: 노이즈 세부 줄이고 3단 붓터치 색면(CONSTANT)
        f_ = g.ramp(g.noise(mp.outputs[0], sc_ * 0.6, 1.5), [(0.0, '#000000'), (0.46, '#808080'), (0.58, '#FFFFFF')], 'CONSTANT')
        return g.mixc(f_, C(h1), C(h2))
    return f

# ------------------------------------------------------------ mesh builder
class MB:
    def __init__(s): s.V = []; s.loops = []; s.sizes = []; s.cols = []; s.nrm = []; s.uv = []; s.aux = []; s.n = 0
    def add(s, V, loops, sizes, col, nrm=None, uv=None, aux=None):
        V = np.asarray(V, np.float64).reshape(-1, 3)
        s.V.append(V); s.loops.append(np.asarray(loops, np.int64) + s.n); s.sizes.append(np.asarray(sizes, np.int64))
        col = np.asarray(col, np.float64)
        s.cols.append(np.broadcast_to(col, V.shape).copy() if col.ndim == 1 else col.reshape(-1, 3))
        s.nrm.append(None if nrm is None else np.asarray(nrm, np.float64).reshape(-1, 3))
        s.uv.append(np.zeros((len(V), 2)) if uv is None else np.asarray(uv, np.float64).reshape(-1, 2))
        s.aux.append(aux or {})
        s.n += len(V)
    def ntri(s): return int(sum((z - 2).sum() for z in s.sizes))
    def build(s, name, mat, loc=(0, 0, 0), smooth=True, custom=False, coll=None):
        if not s.V: return None
        V = np.concatenate(s.V) - np.array(loc); lp = np.concatenate(s.loops); sz = np.concatenate(s.sizes)
        cl = np.concatenate(s.cols); uv = np.concatenate(s.uv)
        me = bpy.data.meshes.new(name)
        me.vertices.add(len(V)); me.vertices.foreach_set('co', V.astype(np.float32).ravel())
        me.loops.add(len(lp)); me.loops.foreach_set('vertex_index', lp.astype(np.int32))
        me.polygons.add(len(sz)); st = np.concatenate([[0], np.cumsum(sz)[:-1]])
        me.polygons.foreach_set('loop_start', st.astype(np.int32))
        me.update(calc_edges=True)
        ca = me.color_attributes.new('col', 'FLOAT_COLOR', 'POINT')
        ca.data.foreach_set('color', np.concatenate([cl, np.ones((len(cl), 1))], 1).astype(np.float32).ravel())
        ul = me.uv_layers.new(name='UVMap'); ul.data.foreach_set('uv', uv[lp].astype(np.float32).ravel())
        names = set(k for a in s.aux for k in a)
        for nm in names:
            arr = np.concatenate([a.get(nm, np.zeros((len(v), 3))) for a, v in zip(s.aux, s.V)])
            at_ = me.attributes.new(nm, 'FLOAT_VECTOR', 'POINT'); at_.data.foreach_set('vector', arr.astype(np.float32).ravel())
        if smooth: me.shade_smooth()
        if custom:
            nr = [a if a is not None else np.tile([0, 0, 1.0], (len(v), 1)) for a, v in zip(s.nrm, s.V)]
            nr = np.concatenate(nr); nr /= np.linalg.norm(nr, axis=1, keepdims=True) + 1e-9
            me.normals_split_custom_set_from_vertices(nr.tolist())
        o = bpy.data.objects.new(name, me); (coll or bpy.context.scene.collection).objects.link(o); o.location = loc
        me.materials.append(mat); return o

def frames_from(ydir, up=(0, 0, 1), roll=None):
    """인스턴스별 회전행렬(열 = x,y,z): y = ydir, z ≈ up 쪽"""
    yv = ydir / (np.linalg.norm(ydir, axis=1, keepdims=True) + 1e-9)
    upv = np.broadcast_to(np.asarray(up, float), yv.shape) if np.ndim(up) == 1 else np.asarray(up, float)
    x = np.cross(yv, upv); bad = np.linalg.norm(x, axis=1) < 1e-4
    x[bad] = np.cross(yv[bad], [1, 0, 0]); x /= np.linalg.norm(x, axis=1, keepdims=True)
    z = np.cross(x, yv)
    if roll is not None:
        c, s = np.cos(roll)[:, None], np.sin(roll)[:, None]
        x, z = x * c + z * s, -x * s + z * c
    return np.stack([x, yv, z], 2)

def instance(mb, tmpl, P, R, S, cols, nrm_dir=None, nrm_w=0.0):
    """tmpl: dict V,lp,sz,uv(,N) / R (N,3,3) / S 스칼라 or (N,) / cols (N,3) or (N,nv,3)"""
    V0 = tmpl['V']; N = len(P); nv = len(V0)
    S = np.broadcast_to(np.asarray(S, float), (N,))
    Vt = np.einsum('nij,kj->nki', R, V0) * S[:, None, None] + P[:, None, :]
    loops = (tmpl['lp'][None, :] + (np.arange(N) * nv)[:, None]).ravel(); sizes = np.tile(tmpl['sz'], N)
    cols = np.asarray(cols, float)
    col = np.repeat(cols, nv, 0) if cols.ndim == 2 else cols.reshape(-1, 3)
    if 'cmul' in tmpl: col = col * np.tile(tmpl['cmul'], (N, 1))
    nrm = None
    if 'N' in tmpl or nrm_dir is not None:
        n0 = tmpl.get('N', np.tile([0, 0, 1.0], (nv, 1)))
        ln = np.einsum('nij,kj->nki', R, n0).reshape(-1, 3)
        if nrm_dir is not None:
            d = np.asarray(nrm_dir, float)
            d = np.repeat(d, nv, 0) if d.shape[0] == N else d
            ln = (1 - nrm_w) * ln + nrm_w * d
        nrm = ln
    mb.add(Vt.reshape(-1, 3), loops, sizes, col, nrm, np.tile(tmpl['uv'], (N, 1)))

def ptf(pts):
    """평행이동 프레임(비틀림 없는 튜브)"""
    T = np.gradient(pts, axis=0); T /= np.linalg.norm(T, axis=1, keepdims=True) + 1e-9
    k = len(pts); Nn = np.zeros_like(pts); Bn = np.zeros_like(pts)
    a = np.cross(T[0], [0, 0, 1.0])
    if np.linalg.norm(a) < 1e-3: a = np.cross(T[0], [1, 0, 0])
    Nn[0] = a / np.linalg.norm(a)
    for i in range(1, k):
        v = Nn[i - 1] - T[i] * np.dot(Nn[i - 1], T[i]); Nn[i] = v / (np.linalg.norm(v) + 1e-12)
    Bn = np.cross(T, Nn)
    return T, Nn, Bn

def tube(mb, pts, rad, col, seg=8, cap=True, uvx=None, rfn=None, cen=False):
    """rad: (k,)  rfn(i, ang) → 반지름 배수(줄기 골·껍질 요철)"""
    pts = np.asarray(pts, float); k = len(pts); rad = np.broadcast_to(np.asarray(rad, float), (k,))
    T, Nn, Bn = ptf(pts)
    a = np.linspace(0, 2 * np.pi, seg, endpoint=False)
    mult = np.ones((k, seg)) if rfn is None else rfn(np.arange(k)[:, None] / max(1, k - 1), a[None, :])
    ring = pts[:, None, :] + (rad[:, None] * mult)[:, :, None] * (np.cos(a)[None, :, None] * Nn[:, None, :] + np.sin(a)[None, :, None] * Bn[:, None, :])
    V = ring.reshape(-1, 3)
    i = np.arange(k - 1)[:, None]; j = np.arange(seg)[None, :]; j2 = (j + 1) % seg
    q = np.stack([i * seg + j, i * seg + j2, (i + 1) * seg + j2, (i + 1) * seg + j], -1).reshape(-1)
    lp = list(q); sz = [4] * ((k - 1) * seg)
    if cap:
        lp += list(reversed(range(seg))); sz.append(seg)
        lp += [(k - 1) * seg + jj for jj in range(seg)]; sz.append(seg)
    col = np.asarray(col, float)
    if col.ndim == 2 and len(col) == k: col = np.repeat(col, seg, 0)
    uv = None
    if uvx is not None:   # 줄기 텍스처 영역 (u0,v0,u1,v1)
        u0, v0, u1, v1 = uvx
        uu = np.tile(u0 + (u1 - u0) * (np.arange(seg) / seg), k); vv = np.repeat(v0 + (v1 - v0) * np.linspace(0, 1, k), seg)
        uv = np.stack([uu, vv], 1)
    aux = None
    if cen:
        aux = {'cen': np.repeat(pts, seg, 0), 'rad': np.repeat(np.stack([rad, np.zeros(k), np.zeros(k)], 1), seg, 0)}
    mb.add(V, lp, sz, col, None, uv, aux)

# ------------------------------------------------------------ planar organ template (CDT)
def resample(poly, n):
    """닫히지 않은 폴리라인을 호 길이 기준 n점으로"""
    d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(poly, axis=0), axis=1))]
    s = np.linspace(0, d[-1], n)
    return np.stack([np.interp(s, d, poly[:, i]) for i in range(poly.shape[1])], 1)

def adaptive(poly, tol):
    """Douglas–Peucker (끝점 유지)"""
    keep = np.zeros(len(poly), bool); keep[0] = keep[-1] = True; st = [(0, len(poly) - 1)]
    while st:
        a, b = st.pop()
        if b - a < 2: continue
        p0, p1 = poly[a], poly[b]; seg = p1 - p0; L = np.linalg.norm(seg) + 1e-12
        pts = poly[a + 1:b]; d = np.abs(np.cross(seg, pts - p0)) / L
        k = int(np.argmax(d))
        if d[k] > tol: keep[a + 1 + k] = True; st += [(a, a + 1 + k), (a + 1 + k, b)]
    return poly[keep]

def inside(P, poly):
    x, y = P[:, 0][:, None], P[:, 1][:, None]
    x0, y0 = poly[:, 0][None], poly[:, 1][None]; x1, y1 = np.roll(poly[:, 0], -1)[None], np.roll(poly[:, 1], -1)[None]
    c = ((y0 > y) != (y1 > y)) & (x < (x1 - x0) * (y - y0) / (y1 - y0 + 1e-12) + x0)
    return (c.sum(1) % 2) == 1

def seg_dist(P, A, B):
    """점들 P(M,2)에서 선분 집합 A,B(K,2)까지 최소거리 + 그 선분의 t"""
    AB = B - A; L2 = (AB ** 2).sum(1) + 1e-12
    t = np.clip(((P[:, None, :] - A[None]) * AB[None]).sum(2) / L2[None], 0, 1)
    D = np.linalg.norm(P[:, None, :] - (A[None] + t[..., None] * AB[None]), axis=2)
    k = D.argmin(1); return D[np.arange(len(P)), k], t[np.arange(len(P)), k], k

def organ(outline, lines=(), fill=0.05, margin=0.6, zfn=None, rng=None):
    """outline: 반시계 닫힌 다각형(2D). lines: 내부 구속선(잎맥 → 접힘선).
    반환: V(n,3) 정점, lp, sz, P2(2D 원좌표)"""
    rng = rng or np.random.default_rng(0)
    pts = [Vector((float(x), float(y))) for x, y in outline]; nO = len(pts)
    edges = []
    for ln in lines:
        b = len(pts)
        for x, y in ln: pts.append(Vector((float(x), float(y))))
        edges += [(b + i, b + i + 1) for i in range(len(ln) - 1)]
    # 내부 채움점 (지터 격자, 외곽에서 margin*fill 이상 떨어진 것만)
    xs = np.arange(outline[:, 0].min(), outline[:, 0].max(), fill); ys = np.arange(outline[:, 1].min(), outline[:, 1].max(), fill * 0.87)
    gx, gy = np.meshgrid(xs, ys); gx = gx + (np.arange(len(ys))[:, None] % 2) * fill * 0.5
    G2 = np.stack([gx.ravel(), gy.ravel()], 1) + rng.normal(0, fill * 0.08, (gx.size, 2))
    G2 = G2[inside(G2, outline)]
    if len(G2):
        A = outline; B = np.roll(outline, -1, 0)
        d, _, _ = seg_dist(G2, A, B); G2 = G2[d > fill * margin]
        allL = [np.asarray(l) for l in lines if len(l) > 1]
        if allL:
            LA = np.concatenate([l[:-1] for l in allL]); LB = np.concatenate([l[1:] for l in allL])
            d, _, _ = seg_dist(G2, LA, LB); G2 = G2[d > fill * 0.45]
    for x, y in G2: pts.append(Vector((float(x), float(y))))
    res = mg.delaunay_2d_cdt(pts, edges, [list(range(nO))], 1, 1e-7)
    P2 = np.array([[v.x, v.y] for v in res[0]]); F = res[2]
    z = zfn(P2) if zfn else np.zeros(len(P2))
    V = np.c_[P2, z]
    lp = np.array([i for f in F for i in f]); sz = np.array([len(f) for f in F])
    # 면 방향(+z) 통일
    return V, lp, sz, P2

def vnormals(V, lp, sz):
    N = np.zeros_like(V); st = 0
    for s in np.unique(sz):
        pass
    idx = np.concatenate([[0], np.cumsum(sz)])
    for k in range(len(sz)):
        f = lp[idx[k]:idx[k + 1]]
        n = np.cross(V[f[1]] - V[f[0]], V[f[2]] - V[f[0]])
        N[f] += n
    return N / (np.linalg.norm(N, axis=1, keepdims=True) + 1e-12)

def tri_normals_fast(V, lp, sz):
    """삼각형만 가정한 빠른 정점 법선"""
    if not np.all(sz == 3): return vnormals(V, lp, sz)
    f = lp.reshape(-1, 3); n = np.cross(V[f[:, 1]] - V[f[:, 0]], V[f[:, 2]] - V[f[:, 0]])
    N = np.zeros_like(V)
    for c in range(3): np.add.at(N, f[:, c], n)
    return N / (np.linalg.norm(N, axis=1, keepdims=True) + 1e-12)

# ------------------------------------------------------------ atlas
class Atlas:
    def __init__(s, size=4096, tile=512):
        s.size = size; s.tile = tile; s.n = size // tile; s.k = 0
        s.px = np.ones((size, size, 4), np.float32); s.px[..., :3] = 0.5
    def alloc(s, w=1, h=1):
        """타일 w×h 할당 → (u0,v0,u1,v1), 픽셀 슬라이스"""
        while True:
            cx, cy = s.k % s.n, s.k // s.n
            if cx + w <= s.n: break
            s.k += s.n - cx
        s.k += w  # 단순: 같은 행에 w칸
        if h > 1: pass
        T = s.tile
        u0, v0 = cx * T / s.size, cy * T / s.size
        return (u0, v0, u0 + w * T / s.size, v0 + h * T / s.size), (cy * T, cx * T, h * T, w * T)
    def paint(s, rect_px, fn):
        """fn(X,Y in 0..1 grid) → rgb (H,W,3)"""
        r0, c0, h, w = rect_px
        X, Y = np.meshgrid((np.arange(w) + .5) / w, (np.arange(h) + .5) / h)
        s.px[r0:r0 + h, c0:c0 + w, :3] = fn(X, Y)
    def image(s, name='atlas'):
        img = bpy.data.images.new(name, s.size, s.size, float_buffer=True)
        img.pixels.foreach_set(s.px.ravel()); img.pack(); return img

# ------------------------------------------------------------ stage
def stage(sun_e=4.3, sun_rot=(45, 0, 160), world=True):
    sc = bpy.context.scene
    w = bpy.data.worlds.new('sky'); sc.world = w; w.use_nodes = True
    N = w.node_tree.nodes; Lk = w.node_tree.links; bg = N['Background']
    tc = N.new('ShaderNodeTexCoord'); sp = N.new('ShaderNodeSeparateXYZ'); Lk.new(tc.outputs['Window'], sp.inputs[0])
    rp = N.new('ShaderNodeValToRGB'); e = rp.color_ramp.elements
    e[0].position, e[0].color = 0.0, C('#F1E4D6'); e[1].position, e[1].color = 1.0, C('#86A6DC'); e.new(0.45).color = C('#CCD8EE')
    Lk.new(sp.outputs['Y'], rp.inputs[0])
    lpn = N.new('ShaderNodeLightPath'); mx = N.new('ShaderNodeMix'); mx.data_type = 'RGBA'
    Lk.new(lpn.outputs['Is Camera Ray'], mx.inputs[0]); mx.inputs[6].default_value = C('#BCC9E6'); Lk.new(rp.outputs[0], mx.inputs[7]); Lk.new(mx.outputs[2], bg.inputs['Color'])
    ws = N.new('ShaderNodeMath'); ws.operation = 'MULTIPLY_ADD'; Lk.new(lpn.outputs['Is Camera Ray'], ws.inputs[0]); ws.inputs[1].default_value = 0.62; ws.inputs[2].default_value = 0.38
    Lk.new(ws.outputs[0], bg.inputs['Strength'])
    sd = bpy.data.lights.new('sun', 'SUN'); sd.energy = sun_e; sd.color = (1.0, 0.9, 0.76); sd.angle = math.radians(1.2)
    sd.shadow_filter_radius = 0.6
    if hasattr(sd, 'shadow_maximum_resolution'): sd.shadow_maximum_resolution = 0.005
    sun = bpy.data.objects.new('sun', sd); sc.collection.objects.link(sun); sun.rotation_euler = Euler([math.radians(a) for a in sun_rot])
    sc.render.engine = 'BLENDER_EEVEE'; sc.view_settings.view_transform = 'Standard'
    try: sc.eevee.shadow_pool_size = '2048'
    except Exception: pass
    for a, v in (('shadow_ray_count', 2), ('shadow_step_count', 10)):
        if hasattr(sc.eevee, a): setattr(sc.eevee, a, v)
    cd = bpy.data.cameras.new('cam'); cam = bpy.data.objects.new('cam', cd); sc.collection.objects.link(cam); sc.camera = cam
    return cam, sun

def place(cam, az, el, dist, tgt, lens=50):
    cam.data.lens = lens; T = Vector(tgt)
    d = Matrix.Rotation(math.radians(az), 3, 'Z') @ Vector((0, -math.cos(math.radians(el)), math.sin(math.radians(el))))
    cam.location = T + d * dist; cam.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
    cam.data.clip_start = 0.005; cam.data.clip_end = 200

def render(path, rx=1280, ry=720, spp=32):
    sc = bpy.context.scene
    sc.render.resolution_x, sc.render.resolution_y = rx, ry
    try: sc.eevee.taa_render_samples = spp
    except Exception: pass
    sc.render.image_settings.file_format = 'PNG'; sc.render.filepath = path; bpy.ops.render.render(write_still=True)
