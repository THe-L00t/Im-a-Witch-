# 꽃 — 데이지(Bellis perennis) · 해어벨(Campanula rotundifolia) · 토끼풀(Trifolium repens) · 미나리아재비(Ranunculus acris)
# 모두 실제 크기(미터). 최소 단위(꽃잎·잎·소화) → 줄기·잎 배치 → 군락.
import numpy as np, math
from lib4 import *
from sdf2 import capsule, disk, smin, smax, contour, simplify_closed

# ------------------------------------------------------------------ 공통: SDF 평면 기관
def organ_sdf(atlas, F, box, veins, zfn, paint, tol=0.003, mx=0.04, fill=0.09, res=0.004, rng=None):
    """좌표는 기관 길이=1 정규화. F: 2D SDF, paint(P, ins, de, dv) → rgb"""
    rng = rng or np.random.default_rng(0)
    raw = contour(F, box, res)
    poly = simplify_closed(raw, tol, mx)
    V, lp, sz, P2 = organ(poly, veins, fill=fill, margin=0.55, zfn=zfn, rng=rng)
    uvr, rect = atlas.alloc()
    x0, x1, y0, y1 = box
    def fn(X, Y):
        P = np.stack([(x0 + (x1 - x0) * X).ravel(), (y0 + (y1 - y0) * Y).ravel()], 1)
        ins = np.zeros(len(P), bool); de = np.empty(len(P)); dv = np.full(len(P), 9.0)
        A_ = poly; B_ = np.roll(poly, -1, 0)
        VA = np.concatenate([v[:-1] for v in veins]) if veins else None; VB = np.concatenate([v[1:] for v in veins]) if veins else None
        for c in range(0, len(P), 8192):
            q = P[c:c + 8192]; ins[c:c + 8192] = inside(q, poly); de[c:c + 8192] = seg_dist(q, A_, B_)[0]
            if veins: dv[c:c + 8192] = seg_dist(q, VA, VB)[0]
        return paint(P, ins, de, dv).reshape(X.shape + (3,))
    atlas.paint(rect, fn)
    uv = np.stack([uvr[0] + (P2[:, 0] - x0) / (x1 - x0) * (uvr[2] - uvr[0]), uvr[1] + (P2[:, 1] - y0) / (y1 - y0) * (uvr[3] - uvr[1])], 1)
    N = tri_normals_fast(V, lp, sz)
    return dict(V=V, lp=lp, sz=sz, uv=uv, N=N, poly=poly, uvr=uvr, box=box)

def uv_at(T, x, y):
    x0, x1, y0, y1 = T['box']; u = T['uvr']
    return np.array([u[0] + (x - x0) / (x1 - x0) * (u[2] - u[0]), u[1] + (y - y0) / (y1 - y0) * (u[3] - u[1])])

def lerpc(a, b, t): return a * (1 - t)[:, None] + b * t[:, None]

def petiole_add(T, L, r, col_uv, z0=0.0, seg=4):
    """기관 원점(0,0)에 아래로(−y) 잎자루 붙이기 (템플릿에 합침)"""
    nb = len(T['V']); ang = np.linspace(0, 2 * np.pi, seg, endpoint=False)
    rings = []
    for yy, rr in ((-L, r * 1.1), (0.01, r)):
        rings += [[np.cos(a) * rr, yy, z0 + np.sin(a) * rr] for a in ang]
    lp = []
    for j in range(seg): lp += [nb + j, nb + (j + 1) % seg, nb + seg + (j + 1) % seg, nb + seg + j]
    T['V'] = np.concatenate([T['V'], rings]); T['lp'] = np.concatenate([T['lp'], lp]); T['sz'] = np.concatenate([T['sz'], [4] * seg])
    T['uv'] = np.concatenate([T['uv'], np.tile(col_uv, (2 * seg, 1))])
    T['N'] = np.concatenate([T['N'], np.tile([0, 0, 1.0], (2 * seg, 1))])
    return T

# ------------------------------------------------------------------ 데이지
# 체크: 땅에 붙은 로제트 주걱형 잎(물결 톱니, 날개 달린 잎자루), 잎 없는 꽃줄기 3~10cm,
# 두상화 지름 1.5~2.5cm: 총포 녹색 1열, 설상화 2열 40장 내외(흰색, 끝 뒷면 분홍), 노란 반구형 관상화반(나선 배열)
def daisy_parts(atlas, rng):
    P = {}
    # 주걱형 잎(길이 1 정규화)
    def F(Q):
        f = capsule(Q, (0, 0.0), (0, 0.55), 0.035, 0.13)
        f = smin(f, disk(Q, (0, 0.72), 0.22), 0.12)
        ang = np.arctan2(Q[:, 1] - 0.6, Q[:, 0]); r = np.hypot(Q[:, 0], Q[:, 1] - 0.6)
        return f + 0.012 * np.clip((Q[:, 1] - 0.45) / 0.2, 0, 1) * np.abs(np.sin(ang * 9))
    mid = np.stack([np.zeros(12), np.linspace(0.0, 0.88, 12)], 1)
    def paint(Q, ins, de, dv):
        c = np.tile(L3('#5E7F36'), (len(Q), 1)) * (0.9 + 0.15 * np.clip(1 - np.abs(Q[:, 0]) / 0.2, 0, 1))[:, None]
        c = lerpc(c, L3('#9DB268'), np.clip(1 - dv / 0.012, 0, 1) * (Q[:, 1] < 0.85))
        c = lerpc(c, L3('#6E8F42') * 1.1, np.exp(-de / 0.01) * 0.4)
        return c
    P['leaf'] = organ_sdf(atlas, F, (-0.3, 0.3, -0.05, 1.0), [mid],
                          lambda Q: 0.12 * np.abs(Q[:, 0]) - 0.15 * (Q[:, 1] - 0.4) ** 2 * (Q[:, 1] > 0.4) + 0.02 * np.sin(Q[:, 1] * 9) * np.abs(Q[:, 0]) * 3,
                          paint, tol=0.0025, mx=0.035, fill=0.08, res=0.003)
    # 설상화(혀꽃): 길이 1, 폭 0.16, 끝 얕은 3톱니
    def Fr(Q):
        f = capsule(Q, (0, 0.04), (0, 0.9), 0.045, 0.1)
        notch = disk(Q, (0, 1.0), 0.045)
        return np.maximum(f, -notch)
    def paint_r(Q, ins, de, dv):
        t = np.clip(Q[:, 1], 0, 1)
        c = lerpc(np.tile(L3('#FFFDF6'), (len(Q), 1)), L3('#F4E8E0'), np.exp(-np.abs(Q[:, 0]) / 0.01) * 0.25)
        c = lerpc(c, L3('#E2C9A0'), np.clip(1 - t / 0.12, 0, 1))
        return c
    P['ray'] = organ_sdf(atlas, Fr, (-0.18, 0.18, -0.02, 1.02), [], lambda Q: 0.18 * np.abs(Q[:, 0]) + 0.1 * Q[:, 1] ** 2, paint_r, tol=0.003, mx=0.06, fill=0.2, res=0.004)
    # 총포 조각
    def Fb(Q): return capsule(Q, (0, 0.05), (0, 0.8), 0.12, 0.08)
    P['bract'] = organ_sdf(atlas, Fb, (-0.3, 0.3, -0.05, 1.0), [], lambda Q: 0.3 * np.abs(Q[:, 0]),
                           lambda Q, i, de, dv: lerpc(np.tile(L3('#5E7A3A'), (len(Q), 1)), L3('#8FA060'), np.exp(-de / 0.04) * 0.5), fill=0.3, mx=0.08)
    return P

def daisy(rng, c, P, M, scale=1.0):
    """c: 위치(x,y,z). M: dict of MB: 'herb' """
    mb = M['herb']; s = scale * rng.uniform(0.85, 1.15)
    # 로제트
    nl = int(rng.integers(8, 15)); a0 = rng.uniform(0, 6.283)
    pos, yd, up, S, cl = [], [], [], [], []
    for k in range(nl):
        a = a0 + k * 2.39996; el = rng.uniform(0.08, 0.35)
        d = np.array([np.cos(a) * np.cos(el), np.sin(a) * np.cos(el), np.sin(el)])
        pos.append(np.array(c) + [0, 0, 0.002]); yd.append(d); up.append([0, 0, 1]); S.append(0.045 * s * rng.uniform(0.7, 1.2))
        cl.append(np.ones(3) * rng.uniform(0.88, 1.08))
    T = P['leaf']
    instance(mb, T, np.array(pos), frames_from(np.array(yd), up=np.array(up, float)), np.array(S), np.array(cl))
    # 꽃줄기 + 두상화 (1~3)
    for h_i in range(int(rng.integers(1, 4))):
        h = rng.uniform(0.04, 0.10) * s; a = rng.uniform(0, 6.283); lean = rng.uniform(0.05, 0.25)
        t = np.linspace(0, 1, 7)
        pts = np.stack([c[0] + np.cos(a) * lean * h * t ** 1.5, c[1] + np.sin(a) * lean * h * t ** 1.5, c[2] + h * t], 1)
        tube(mb, pts, np.linspace(0.0011, 0.0009, 7) * s, L3('#7E9A52'), seg=5, uvx=M['uv_stem'])
        top = pts[-1]; ax = np.array([np.cos(a) * 0.25, np.sin(a) * 0.25, 1.0]) + rng.normal(0, 0.12, 3); ax /= np.linalg.norm(ax)
        bud = rng.random() < 0.18
        daisy_head(rng, mb, top, ax, P, s * rng.uniform(0.9, 1.1), bud, M)

def daisy_head(rng, mb, top, ax, P, s, bud, M):
    e1 = np.cross(ax, [0, 0, 1.0]);  e1 = e1 / (np.linalg.norm(e1) + 1e-9) if np.linalg.norm(e1) > 1e-4 else np.array([1.0, 0, 0]); e2 = np.cross(ax, e1)
    R = 0.0105 * s                                    # 혀꽃 길이
    # 총포
    nb = 13; pos, yd, up = [], [], []
    for k in range(nb):
        a = k / nb * 6.283; rd = np.cos(a) * e1 + np.sin(a) * e2
        pos.append(top - ax * 0.0012 * s); yd.append((ax * 1.0 - rd * 0.42) if bud else (rd * 0.55 + ax * 0.8)); up.append(rd)
    instance(mb, P['bract'], np.array(pos), frames_from(np.array(yd), up=np.array(up)), (0.0058 if bud else 0.0042) * s, np.ones((nb, 3)))
    # 혀꽃 2열
    nr = int(rng.integers(34, 46)); pos, yd, up, cl, S = [], [], [], [], []
    for k in range(nr):
        a = k * 2.39996 + rng.normal(0, 0.03); rd = np.cos(a) * e1 + np.sin(a) * e2
        row = k % 2
        if bud: d = ax * 1.0 - rd * 0.3
        else: d = rd + ax * (0.04 + 0.1 * row + rng.normal(0, 0.05))
        pos.append(top + ax * 0.0008 * s + rd * 0.0025 * s); yd.append(d); up.append(ax - rd * 0.2)
        tip_pink = rng.random() < 0.35
        cl.append((np.array([0.95, 0.62, 0.7]) if bud else np.array([1.0, 0.93, 0.95])) if tip_pink or bud else np.ones(3)); S.append(R * (0.32 if bud else rng.uniform(0.9, 1.08)))
    instance(mb, P['ray'], np.array(pos), frames_from(np.array(yd), up=np.array(up)), np.array(S), np.array(cl))
    if bud: return
    # 관상화반: 반구 + 나선 배열 작은 관상화(오각 기둥 끝 돌기)
    rdisc = 0.0034 * s; n = 70
    k = np.arange(n); r = rdisc * np.sqrt((k + 0.5) / n); a = k * 2.39996
    hgt = 0.0018 * s * (1 - (r / rdisc) ** 2) + 0.0006 * s
    P0 = top[None] + ax[None] * hgt[:, None] + (np.cos(a)[:, None] * e1 + np.sin(a)[:, None] * e2) * r[:, None]
    nrm = ax[None] * 1.0 + (np.cos(a)[:, None] * e1 + np.sin(a)[:, None] * e2) * (r / rdisc)[:, None] * 0.9
    ring = np.linspace(0, 2 * np.pi, 5, endpoint=False)
    tm = {'V': np.array([[np.cos(q) * 0.5, 0, np.sin(q) * 0.5] for q in ring] + [[np.cos(q) * 0.5, 1, np.sin(q) * 0.5] for q in ring] + [[0, 1.25, 0]]),
          'lp': np.array(sum([[j, (j + 1) % 5, 5 + (j + 1) % 5, 5 + j] for j in range(5)], []) + sum([[5 + j, 5 + (j + 1) % 5, 10] for j in range(5)], [])),
          'sz': np.array([4] * 5 + [3] * 5)}
    tm['uv'] = np.tile(M['uv_white'], (11, 1))
    young = (r / rdisc) < 0.45
    cols = np.where(young[:, None], L3('#D9B13C')[None] * 1.0, L3('#E9C64F')[None])
    instance(mb, tm, P0, frames_from(nrm), 0.0011 * s, cols)
    # 바닥 반구(꽃턱)
    hemi = []
    th = np.linspace(0, 2 * np.pi, 12, endpoint=False)
    tube(mb, np.array([top - ax * 0.0006 * s, top + ax * 0.0009 * s]), np.array([rdisc * 0.95, rdisc * 1.0]), L3('#C9A23A'), seg=12, uvx=None)

# ------------------------------------------------------------------ 해어벨 (둥근잎초롱꽃)
# 체크: 가는 철사 같은 줄기 15~40cm, 선형 줄기잎(어긋나기), 위에서 1~5개 꽃자루로 갈라짐, 꽃은 고개 숙인 종(1.5~2cm),
# 꽃부리 5갈래(1/3까지 갈라짐, 삼각형 열편 끝 살짝 젖혀짐), 다섯 모서리 맥, 꽃받침 5개 바늘형 벌어짐, 안쪽 흰 암술대(3갈래)
def bell_tmpl(atlas, rng, nu=40, nv=12):
    uvr, rect = atlas.alloc()
    def fn(X, Y):
        u = X; v = Y
        lob = np.abs(((u * 5) % 1) - 0.5)                     # 0 = 열편 중앙
        vein = np.exp(-(lob / 0.025) ** 2) * (v > 0.1)
        base = lerpc(np.tile(L3('#7E66B4'), (u.size, 1)), L3('#9C86D0'), np.clip(v.ravel(), 0, 1))
        base = lerpc(base, L3('#5E4A92'), vein.ravel() * 0.55)
        base = lerpc(base, L3('#D9D0EC'), np.clip(1 - v.ravel() / 0.12, 0, 1) * 0.6)
        return base.reshape(X.shape + (3,))
    atlas.paint(rect, fn)
    L = 1.0; depth = 0.33; th = 0.025
    us = np.linspace(0, 1, nu, endpoint=False)
    lobe = np.abs(((us * 5) % 1) - 0.5) * 2                   # 0 중앙 ~ 1 갈래 사이
    vmax = 1 - depth * lobe ** 1.6
    Vo = []; Vi = []; UVo = []
    for j in range(nv + 1):
        f = j / nv; v = f * vmax
        R = 0.12 + 0.30 * v ** 0.9 + 0.22 * np.clip(v - 0.72, 0, None) ** 1.5 * 4 * (1 - lobe) ** 0.5
        R = R * (1 + 0.05 * np.cos(us * 2 * np.pi * 5))      # 다섯 모서리
        a = us * 2 * np.pi
        Vo.append(np.stack([np.cos(a) * R, np.sin(a) * R, v * L], 1))
        Vi.append(np.stack([np.cos(a) * (R - th), np.sin(a) * (R - th), v * L + th * 0.5], 1))
        UVo.append(np.stack([uvr[0] + us * (uvr[2] - uvr[0]), uvr[1] + v * (uvr[3] - uvr[1])], 1))
    Vo = np.concatenate(Vo); Vi = np.concatenate(Vi); UV = np.concatenate(UVo)
    V = np.concatenate([Vo, Vi]); UV = np.concatenate([UV, UV]); off = len(Vo)
    lp = []; sz = []
    for j in range(nv):
        for i in range(nu):
            i2 = (i + 1) % nu
            a, b, c_, d = j * nu + i, j * nu + i2, (j + 1) * nu + i2, (j + 1) * nu + i
            lp += [a, b, c_, d]; sz.append(4)                          # 바깥
            lp += [off + d, off + c_, off + b, off + a]; sz.append(4)  # 안쪽(반대 방향)
    j = nv
    for i in range(nu):
        i2 = (i + 1) % nu
        lp += [j * nu + i, j * nu + i2, off + j * nu + i2, off + j * nu + i]; sz.append(4)   # 가장자리 두께
    lp += list(range(nu))[::-1]; sz.append(nu)
    T = dict(V=V, lp=np.array(lp), sz=np.array(sz), uv=UV)
    T['N'] = vnormals(T['V'], T['lp'], T['sz'])
    return T

def linear_leaf(atlas, col='#5F7F3A'):
    def F(Q): return capsule(Q, (0, 0.0), (0, 0.92), 0.04, 0.012)
    mid = np.stack([np.zeros(6), np.linspace(0, 0.9, 6)], 1)
    return organ_sdf(atlas, F, (-0.1, 0.1, -0.05, 1.0), [mid], lambda Q: 0.6 * np.abs(Q[:, 0]) + 0.05 * Q[:, 1] ** 2,
                     lambda Q, i, de, dv: lerpc(np.tile(L3(col), (len(Q), 1)), L3('#94AC64'), np.clip(1 - dv / 0.01, 0, 1)), tol=0.004, mx=0.1, fill=0.5, res=0.003)

def harebell(rng, c, P, M, scale=1.0):
    mb = M['herb']; s = scale * rng.uniform(0.85, 1.15)
    for st in range(int(rng.integers(1, 4))):
        h = rng.uniform(0.18, 0.36) * s; a = rng.uniform(0, 6.283); lean = rng.uniform(0.05, 0.2)
        t = np.linspace(0, 1, 12)
        b = np.array(c) + [rng.normal(0, 0.006), rng.normal(0, 0.006), 0]
        pts = np.stack([b[0] + np.cos(a) * lean * h * t ** 1.6, b[1] + np.sin(a) * lean * h * t ** 1.6, b[2] + h * t], 1)
        tube(mb, pts, np.linspace(0.00065, 0.00042, 12), L3('#6F8A4A'), seg=5, uvx=M['uv_stem'])
        # 선형 줄기잎 (어긋나기, 아래쪽)
        pos, yd, S = [], [], []
        for k in range(int(rng.integers(4, 8))):
            u = rng.uniform(0.08, 0.6); p = pts[int(u * 11)]
            aa = a + k * 2.4; d = np.array([np.cos(aa), np.sin(aa), 1.6]); pos.append(p); yd.append(d); S.append(rng.uniform(0.025, 0.045))
        instance(mb, P['lin'], np.array(pos), frames_from(np.array(yd)), np.array(S), np.ones((len(pos), 3)))
        # 꽃자루 + 꽃
        top = pts[-1]; nf = int(rng.integers(1, 4))
        for f in range(nf):
            aa = a + f * 2.2 + rng.normal(0, 0.3); pl = rng.uniform(0.015, 0.035)
            p0 = pts[-1 - 2 * f] if f else top
            arc = np.array([p0 + [np.cos(aa) * pl * v, np.sin(aa) * pl * v, pl * (0.9 * v - 1.1 * v * v)] for v in np.linspace(0, 1, 10)])
            tube(mb, arc, np.full(10, 0.0003), L3('#6F8A4A'), seg=4, uvx=M['uv_stem'])
            d = arc[-1] - arc[-2]; d /= np.linalg.norm(d)
            down = d * 0.6 + np.array([0, 0, -1.0]) * 0.8 + rng.normal(0, 0.1, 3); down /= np.linalg.norm(down)
            harebell_flower(rng, mb, arc[-1], down, P, 0.017 * s * rng.uniform(0.9, 1.1), M)

def harebell_flower(rng, mb, p, ax, P, L, M):
    # 종: 템플릿 z축 = 꽃 축 → ax 방향으로
    e1 = np.cross(ax, [0.3, 0.2, 1.0]); e1 /= np.linalg.norm(e1)
    Rz = frames_from(e1[None], up=ax[None])
    instance(mb, P['bell'], p[None] + ax[None] * L * 0.08, Rz, L, np.ones((1, 3)) * rng.uniform(0.92, 1.06))
    # 씨방(작은 구형 → 짧은 기둥) + 꽃받침 5 바늘
    tube(mb, np.array([p - ax * L * 0.12, p + ax * L * 0.1]), np.array([L * 0.06, L * 0.1]), L3('#6F8A4A'), seg=6, uvx=M['uv_stem'])
    e1 = np.cross(ax, [0, 0, 1.0]); e1 /= np.linalg.norm(e1) + 1e-9; e2 = np.cross(ax, e1)
    for k in range(5):
        a = k * 1.2566 + 0.6; rd = np.cos(a) * e1 + np.sin(a) * e2
        q = np.array([p + ax * L * 0.08, p + ax * L * 0.08 + (rd * 0.8 + ax * 0.5) * L * 0.45])
        tube(mb, q, np.array([L * 0.018, L * 0.004]), L3('#6F8A4A'), seg=3, uvx=M['uv_stem'])
    # 암술대(흰색, 3갈래 끝)
    q = np.array([p + ax * L * 0.1, p + ax * L * 0.85])
    tube(mb, q, np.array([L * 0.02, L * 0.016]), L3('#F2EEF4'), seg=4, uvx=M['uv_white_px'])

# ------------------------------------------------------------------ 토끼풀
# 체크: 기는줄기(땅 위를 김, 마디에서 뿌리·잎), 잎자루 5~12cm 곧게, 작은잎 3장(도란형, 끝 오목, 잔톱니, 흰 V자 무늬),
# 두상꽃차례 지름 1.5~2cm 구형, 꽃자루가 잎보다 길다, 소화 40~80(흰색, 아래쪽 묵은 꽃은 아래로 젖혀지고 갈색빛)
def clover_parts(atlas, rng):
    P = {}
    def F(Q):
        f = capsule(Q, (0, 0.0), (0, 0.55), 0.06, 0.36)
        f = smax(f, -disk(Q, (0, 1.02), 0.1), 0.04)                 # 끝 오목
        f = np.maximum(f, Q[:, 1] - 0.97)
        ang = np.arctan2(Q[:, 1], Q[:, 0])
        return f + 0.004 * np.abs(np.sin(ang * 40)) * (Q[:, 1] > 0.3)    # 잔톱니
    mid = np.stack([np.zeros(10), np.linspace(0, 0.9, 10)], 1)
    def paint(Q, ins, de, dv):
        c = np.tile(L3('#4F7A35'), (len(Q), 1))
        # V자 흰 무늬: 잎 중간 높이에서 위로 열린 V
        vline = np.abs(Q[:, 1] - (0.45 + 0.9 * np.abs(Q[:, 0])))
        c = lerpc(c, L3('#B9CF9A'), np.clip(1 - vline / 0.05, 0, 1) * 0.75 * (np.abs(Q[:, 0]) < 0.3))
        c = lerpc(c, L3('#8DAE66'), np.clip(1 - dv / 0.012, 0, 1))
        # 측맥: 많은 평행맥 (중륵에서 비스듬히)
        ph = (Q[:, 1] - np.abs(Q[:, 0]) * 0.9) * 30
        c = lerpc(c, L3('#6C9450'), (np.abs((ph % 1) - 0.5) < 0.08) * 0.35)
        return c
    P['leaflet'] = organ_sdf(atlas, F, (-0.45, 0.45, -0.05, 1.05), [mid], lambda Q: 0.18 * np.abs(Q[:, 0]) - 0.05 * Q[:, 1] ** 2, paint, tol=0.0025, mx=0.06, fill=0.12, res=0.004)
    return P

def clover_patch(rng, c, P, M, n_nodes=None, scale=1.0):
    mb = M['herb']
    nn = n_nodes or int(rng.integers(4, 9))
    p = np.array(c, float); a = rng.uniform(0, 6.283)
    stol = [p.copy()]
    for k in range(nn):
        a += rng.normal(0, 0.5); p = p + np.array([np.cos(a), np.sin(a), 0]) * rng.uniform(0.03, 0.06); p[2] = c[2] + 0.002
        stol.append(p.copy())
    tube(mb, np.array(stol), np.full(len(stol), 0.0013), L3('#8B9A5C'), seg=4, uvx=M['uv_stem'])
    for q in stol[1:]:
        # 잎
        for l in range(int(rng.integers(2, 4))):
            h = rng.uniform(0.03, 0.08) * scale; aa = rng.uniform(0, 6.283); lean = rng.uniform(0.1, 0.35)
            t = np.linspace(0, 1, 6)
            pts = np.stack([q[0] + np.cos(aa) * lean * h * t, q[1] + np.sin(aa) * lean * h * t, q[2] + h * t ** 0.9], 1)
            tube(mb, pts, np.full(6, 0.00055), L3('#86A060'), seg=4, uvx=M['uv_stem'])
            top = pts[-1]; a0 = rng.uniform(0, 6.283); fold = rng.uniform(0.0, 0.35)
            pos, yd, up = [], [], []
            for k in range(3):
                b = a0 + k * 2.094; d = np.array([np.cos(b), np.sin(b), rng.uniform(-0.05, 0.15)])
                pos.append(top); yd.append(d); up.append([0, 0, 1])
            instance(mb, P['leaflet'], np.array(pos), frames_from(np.array(yd), up=np.array(up, float), roll=np.array([fold, -fold, fold * 0.5])), rng.uniform(0.010, 0.016) * scale, np.ones((3, 3)) * rng.uniform(0.9, 1.08))
        # 꽃
        if rng.random() < 0.45:
            h = rng.uniform(0.09, 0.16) * scale; aa = rng.uniform(0, 6.283); lean = rng.uniform(0.05, 0.2)
            t = np.linspace(0, 1, 7)
            pts = np.stack([q[0] + np.cos(aa) * lean * h * t ** 1.4, q[1] + np.sin(aa) * lean * h * t ** 1.4, q[2] + h * t], 1)
            tube(mb, pts, np.full(7, 0.0006), L3('#86A060'), seg=4, uvx=M['uv_stem'])
            clover_head(rng, mb, pts[-1], M, 0.0085 * scale * rng.uniform(0.85, 1.1))

def clover_head(rng, mb, c, M, R):
    n = int(rng.integers(45, 75)); k = np.arange(n)
    zc = 1 - 2 * (k + 0.5) / n; r = np.sqrt(1 - zc ** 2); a = k * 2.39996
    D = np.stack([np.cos(a) * r, np.sin(a) * r, zc], 1)
    old = zc < rng.uniform(-0.5, 0.1)                                 # 아래쪽: 시든 꽃, 아래로 젖힘
    D2 = D.copy(); D2[old] = D[old] * 0.4 + np.array([0, 0, -1.0]) * 0.9
    D2 /= np.linalg.norm(D2, axis=1, keepdims=True)
    from grass import spikelet_tmpl
    T = spikelet_tmpl(); T['uv'] = np.tile(M['uv_white'], (len(T['V']), 1)); T['V'] = T['V'] * np.array([0.62, 1, 0.62])
    cols = np.where(old[:, None], L3('#C9AE96')[None], (L3('#FBF8F0') * rng.uniform(0.96, 1.0))[None])
    cols = np.where((zc > 0.75)[:, None], L3('#E4EBD6')[None], cols)        # 맨 위 봉오리 연녹색
    instance(mb, T, c[None] + D * R * 0.38, frames_from(D2), R * 0.62, cols)

# ------------------------------------------------------------------ 미나리아재비(Ranunculus acris)
# 체크: 뿌리잎 손바닥 모양 3~5 깊게 갈라짐, 각 열편 다시 갈라지고 뾰족한 톱니; 긴 잎자루;
# 줄기 30~70cm 가지침, 꽃 지름 1.8~2.5cm, 광택 노란 꽃잎 5장 사발형(겹침), 수술 다수, 녹색 꽃받침 펼쳐짐
def buttercup_parts(atlas, rng):
    P = {}
    def F(Q):
        f = disk(Q, (0, 0.05), 0.07)
        for ang, L_, sub in ((0, 0.95, 3), (55, 0.82, 3), (-55, 0.82, 3), (110, 0.6, 2), (-110, 0.6, 2)):
            a = np.radians(ang); d = np.array([np.sin(a), np.cos(a)])
            f = smin(f, capsule(Q, (0, 0.05), d * L_ * 0.45 + [0, 0.05], 0.045, 0.1), 0.03)
            base = d * L_ * 0.45 + [0, 0.05]
            for s_ in range(sub):
                aa = a + np.radians((s_ - (sub - 1) / 2) * 32); dd = np.array([np.sin(aa), np.cos(aa)])
                f = smin(f, capsule(Q, base, base + dd * L_ * 0.5, 0.085, 0.05), 0.03)
                tip = base + dd * L_ * 0.5
                for tt in (-1, 1):
                    ta = aa + tt * np.radians(40); f = smin(f, capsule(Q, base + dd * L_ * 0.32, base + dd * L_ * 0.32 + np.array([np.sin(ta), np.cos(ta)]) * 0.13, 0.04, 0.01), 0.015)
        return f
    veins = []
    for ang, L_ in ((0, 0.95), (55, 0.82), (-55, 0.82), (110, 0.6), (-110, 0.6)):
        a = np.radians(ang); d = np.array([np.sin(a), np.cos(a)])
        veins.append(np.array([[0, 0.05], d * L_ * 0.9 + [0, 0.05]]))
    def paint(Q, ins, de, dv):
        c = np.tile(L3('#557A33'), (len(Q), 1))
        c = lerpc(c, L3('#93AE62'), np.clip(1 - dv / 0.012, 0, 1))
        c = lerpc(c, L3('#3F5F2A'), np.exp(-de / 0.008) * 0.25)
        return c
    P['leaf'] = organ_sdf(atlas, F, (-1.05, 1.05, -0.5, 1.05), veins, lambda Q: 0.10 * np.hypot(Q[:, 0], Q[:, 1]) ** 2 - 0.04 * Q[:, 1],
                          paint, tol=0.004, mx=0.05, fill=0.1, res=0.005)
    # 꽃잎: 넓은 도란형
    def Fp(Q): return smin(capsule(Q, (0, 0.05), (0, 0.6), 0.14, 0.44), disk(Q, (0, 0.6), 0.44), 0.05)
    def paint_p(Q, ins, de, dv):
        c = np.tile(L3('#F6D23C'), (len(Q), 1))
        c = lerpc(c, L3('#FFE47A'), np.clip(Q[:, 1] - 0.3, 0, 1) * 0.6)
        c = lerpc(c, L3('#C99A1E'), np.clip(1 - Q[:, 1] / 0.18, 0, 1) * 0.7)
        hl = np.exp(-((Q[:, 0] + 0.1) ** 2 / 0.02 + (Q[:, 1] - 0.62) ** 2 / 0.03))   # 광택 하이라이트
        return lerpc(c, L3('#FFF6C8'), hl * 0.8)
    P['petal'] = organ_sdf(atlas, Fp, (-0.5, 0.5, -0.05, 1.05), [], lambda Q: 0.35 * Q[:, 0] ** 2 + 0.25 * Q[:, 1] ** 2, paint_p, tol=0.003, mx=0.06, fill=0.15)
    def Fs(Q): return capsule(Q, (0, 0.05), (0, 0.7), 0.15, 0.12)
    P['sepal'] = organ_sdf(atlas, Fs, (-0.35, 0.35, -0.05, 0.9), [], lambda Q: 0.3 * Q[:, 0] ** 2,
                           lambda Q, i, de, dv: lerpc(np.tile(L3('#7E9A48'), (len(Q), 1)), L3('#C9C48A'), np.exp(-de / 0.04) * 0.6), fill=0.3, mx=0.08)
    return P

def buttercup(rng, c, P, M, scale=1.0):
    mb = M['herb']; s = scale * rng.uniform(0.85, 1.15)
    # 뿌리잎 로제트 (긴 잎자루, 비스듬히)
    pos, yd, up, S = [], [], [], []
    for k in range(int(rng.integers(4, 8))):
        a = rng.uniform(0, 6.283); pl = rng.uniform(0.06, 0.14) * s; el = rng.uniform(0.6, 1.1)
        t = np.linspace(0, 1, 5); d = np.array([np.cos(a) * np.cos(el), np.sin(a) * np.cos(el), np.sin(el)])
        pts = np.array([np.array(c) + d * pl * v + [0, 0, -0.3 * pl * v * v] for v in t])
        tube(mb, pts, np.full(5, 0.0008), L3('#7A9650'), seg=5, uvx=M['uv_stem'])
        pos.append(pts[-1]); yd.append(np.array([np.cos(a), np.sin(a), 0.1])); up.append([0, 0, 1]); S.append(rng.uniform(0.03, 0.045) * s)
    instance(mb, P['leaf'], np.array(pos), frames_from(np.array(yd), up=np.array(up, float)), np.array(S), np.ones((len(pos), 3)) * rng.uniform(0.9, 1.05))
    # 꽃줄기: 가지침
    h = rng.uniform(0.3, 0.55) * s; a = rng.uniform(0, 6.283); lean = rng.uniform(0.03, 0.12)
    t = np.linspace(0, 1, 10)
    pts = np.stack([c[0] + np.cos(a) * lean * h * t ** 1.5, c[1] + np.sin(a) * lean * h * t ** 1.5, c[2] + h * t], 1)
    tube(mb, pts, np.linspace(0.0013, 0.0008, 10), L3('#7A9650'), seg=5, uvx=M['uv_stem'])
    tops = [pts[-1]]
    for br in range(int(rng.integers(1, 4))):
        j = int(rng.integers(5, 9)); aa = rng.uniform(0, 6.283); bl = rng.uniform(0.06, 0.14) * s
        bp = np.array([pts[j] + np.array([np.cos(aa) * 0.5, np.sin(aa) * 0.5, 1.0]) * bl * v for v in np.linspace(0, 1, 5)])
        tube(mb, bp, np.linspace(0.0008, 0.0006, 5), L3('#7A9650'), seg=4, uvx=M['uv_stem'])
        tops.append(bp[-1])
        # 줄기잎(가늘게 3갈래) → 작게 뿌리잎 템플릿 축소
        instance(mb, P['leaf'], pts[j][None], frames_from(np.array([[np.cos(aa + 1), np.sin(aa + 1), 0.4]])), 0.014 * s, np.ones((1, 3)))
    for tp in tops:
        ax = np.array([0, 0, 1.0]) + rng.normal(0, 0.25, 3); ax /= np.linalg.norm(ax)
        buttercup_flower(rng, mb, tp, ax, P, 0.0105 * s * rng.uniform(0.9, 1.1), M)

def buttercup_flower(rng, mb, c, ax, P, L, M):
    e1 = np.cross(ax, [0, 0, 1.0]); e1 = e1 / (np.linalg.norm(e1) + 1e-9) if np.linalg.norm(e1) > 1e-4 else np.array([1.0, 0, 0]); e2 = np.cross(ax, e1)
    a0 = rng.uniform(0, 6.283); pos, yd, up = [], [], []
    for k in range(5):
        a = a0 + k * 1.2566; rd = np.cos(a) * e1 + np.sin(a) * e2
        pos.append(c + ax * 0.0006); yd.append(rd * 0.9 + ax * 0.42); up.append(ax - rd * 0.45)   # 사발형
    instance(mb, P['petal'], np.array(pos), frames_from(np.array(yd), up=np.array(up)), L, np.ones((5, 3)))
    pos, yd = [], []
    for k in range(5):
        a = a0 + k * 1.2566 + 0.63; rd = np.cos(a) * e1 + np.sin(a) * e2
        pos.append(c); yd.append(rd * 0.9 + ax * 0.2)
    instance(mb, P['sepal'], np.array(pos), frames_from(np.array(yd), up=np.array([ax] * 5)), L * 0.55, np.ones((5, 3)))
    # 수술 다수 + 암술군(녹색 둥근 중심)
    n = 36; k = np.arange(n); r = L * 0.2 * np.sqrt((k + 0.5) / n) + L * 0.06; a = k * 2.39996
    D = ax[None] * 1.0 + (np.cos(a)[:, None] * e1 + np.sin(a)[:, None] * e2) * 0.55
    from grass import spikelet_tmpl
    T = spikelet_tmpl(); T['uv'] = np.tile(M['uv_white'], (len(T['V']), 1)); T['V'] = T['V'] * np.array([0.3, 1, 0.3])
    P0 = c[None] + ax[None] * L * 0.05 + (np.cos(a)[:, None] * e1 + np.sin(a)[:, None] * e2) * r[:, None]
    instance(mb, T, P0, frames_from(D), L * 0.22, np.tile(L3('#E8B828'), (n, 1)))
    tube(mb, np.array([c, c + ax * L * 0.18]), np.array([L * 0.09, L * 0.05]), L3('#9DB45A'), seg=8, uvx=M['uv_stem'])
