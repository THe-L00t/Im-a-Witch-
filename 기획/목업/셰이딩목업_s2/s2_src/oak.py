# 유럽참나무(Quercus robur) — 잎(최소 단위) · 가지끝 잎 모임 · 수형
# 잎 특징 체크: 도란형(윗 1/3이 가장 넓음), 좌우 4~6쌍의 둥근 결각, 깊고 좁은 만입(중륵까지 40~55%),
# 엽저 이저형(작은 귀 모양 돌출), 엽병 매우 짧음(2~5mm), 측맥이 각 열편 끝으로, 좌우 비대칭(어긋난 열편)
import numpy as np, math
from lib4 import *

BOX = (-0.46, 0.46, -0.10, 1.06)   # 잎 좌표 → 아틀라스 타일 매핑 상자

def leaf_outline(rng, tol=0.0018, mx=0.026):
    """열편을 하나씩 배치(뿌리점·방향·도달거리·끝 반지름) → 부드러운 합집합 → 외곽 추출"""
    from sdf2 import capsule, disk, smin, contour, simplify_closed
    lobes = []
    for sgn in (1, -1):
        n = int(rng.integers(4, 7)); sh = rng.uniform(-0.035, 0.035) + (0.03 if sgn < 0 else -0.01)
        for k in range(n):
            u = (k + 0.5) / n
            y = 0.10 + 0.70 * u ** 0.92 + sh + rng.uniform(-0.015, 0.015)
            reach = (0.07 + 0.25 * np.sin(np.pi * min(0.98, y / 0.98) ** 1.35) ** 0.9) * rng.uniform(0.86, 1.1)
            th = np.radians(72 - 30 * u + rng.uniform(-7, 7))
            d = np.array([sgn * np.sin(th), np.cos(th)])
            root = np.array([0.0, y]); tip = root + d * reach
            rt = (0.030 + 0.042 * min(1, reach / 0.28)) * rng.uniform(0.9, 1.12)
            lobes.append(dict(root=root, tip=tip, rr=rt * rng.uniform(1.05, 1.25), rt=rt, d=d, sgn=sgn, tilt=rng.uniform(-0.12, 0.12)))
    term = dict(root=np.array([0.0, 0.78]), tip=np.array([rng.uniform(-0.01, 0.01), 0.955]), rr=0.075, rt=0.058, d=np.array([0, 1.0]), sgn=0, tilt=rng.uniform(-0.05, 0.05))
    aur = [(s * rng.uniform(0.022, 0.03), rng.uniform(0.022, 0.032), rng.uniform(0.016, 0.022)) for s in (1, -1)]
    k_s = rng.uniform(0.022, 0.032)
    def body(P):
        b = capsule(P, (0, 0.035), (0, 0.38), 0.022, 0.085)
        b = np.minimum(b, capsule(P, (0, 0.38), (0, 0.80), 0.085, 0.10))
        for x, y, r in aur: b = smin(b, disk(P, (x, y), r), 0.02)
        return b
    def F(P):
        f = body(P)
        for L in lobes + [term]: f = smin(f, capsule(P, L['root'], L['tip'], L['rr'], L['rt']), k_s)
        f = smin(f, capsule(P, (0, -0.01), (0, 0.05), 0.006, 0.01), 0.004)
        return f + 0.0035 * np.sin(P[:, 0] * 61 + P[:, 1] * 37) * np.sin(P[:, 1] * 53)
    raw = contour(F, (-0.46, 0.46, -0.05, 1.08), 0.0035)
    poly = simplify_closed(raw, tol, mx)
    ymax = poly[:, 1].max()
    s = 1.0 / ymax; poly = poly * s
    for L in lobes + [term]:
        for k in ('root', 'tip'): L[k] = L[k] * s
        L['rr'] *= s; L['rt'] *= s
    veins = [np.stack([0.004 * np.sin(np.linspace(0, 3, 16)), np.linspace(0.0, 0.955, 16)], 1)]
    for L in lobes:
        p0 = L['root'] + np.array([0, -0.045]); end = L['tip'] - L['d'] * 0.03
        c = np.array([end[0] * 0.5, p0[1] + (end[1] - p0[1]) * 0.75])
        tt = np.linspace(0, 1, 7)[:, None]
        veins.append((1 - tt) ** 2 * p0 + 2 * (1 - tt) * tt * c + tt ** 2 * end)
    return dict(poly=poly, veins=veins, lobes=lobes + [term], A=0.3)

def leaf_z(P2, rng, d):
    x, y = P2[:, 0], P2[:, 1]; ax = np.abs(x)
    fold = rng.uniform(0.12, 0.22); arch = rng.uniform(0.10, 0.22); tw = rng.uniform(-0.05, 0.05)
    z = fold * ax - arch * (y - 0.5) ** 2 + tw * x * (y - 0.3)
    # 열편마다 위아래로 살짝 젖힘(가장자리 물결)
    from sdf2 import capsule
    D = np.stack([capsule(P2, L['root'], L['tip'], L['rr'], L['rt']) for L in d['lobes']], 1)
    k = D.argmin(1)
    for i, L in enumerate(d['lobes']):
        m = k == i
        if not m.any(): continue
        out = np.clip((P2[m] - L['root']) @ L['d'] - 0.06, 0, None)
        z[m] += L['tilt'] * out + 0.25 * out ** 2
    return z

def make_leaf_tile(atlas, d, base='#5B7633', vein='#A8B866', mid='#C5CE84'):
    uvr, rect = atlas.alloc()
    poly = d['poly']; veins = d['veins']
    x0, x1, y0, y1 = BOX
    def fn(X, Y):
        x = x0 + (x1 - x0) * X; y = y0 + (y1 - y0) * Y
        P = np.stack([x.ravel(), y.ravel()], 1)
        ins = np.zeros(len(P), bool)
        for c in range(0, len(P), 16384): ins[c:c + 16384] = inside(P[c:c + 16384], poly)
        # 외곽 거리
        A_ = poly; B_ = np.roll(poly, -1, 0)
        de = np.empty(len(P))
        for c in range(0, len(P), 8192): de[c:c + 8192] = seg_dist(P[c:c + 8192], A_, B_)[0]
        # 잎맥 거리
        VA = np.concatenate([v[:-1] for v in veins[1:]]) if len(veins) > 1 else np.zeros((1, 2)); VB = np.concatenate([v[1:] for v in veins[1:]]) if len(veins) > 1 else np.zeros((1, 2))
        dv = np.empty(len(P)); tv = np.empty(len(P))
        for c in range(0, len(P), 8192):
            r_ = seg_dist(P[c:c + 8192], VA, VB); dv[c:c + 8192] = r_[0]
        dm = np.abs(P[:, 0] - 0.004 * np.sin(P[:, 1] * 3 / 0.955))
        b = L3(base); col = np.tile(b, (len(P), 1))
        ax = np.abs(P[:, 0])
        # 중륵 쪽 밝게, 가장자리 살짝 짙게 (애니풍 단순 그라데이션)
        g = np.clip(1 - ax / 0.3, 0, 1)
        col = col * (0.92 + 0.14 * g[:, None])
        col = col * (1 - 0.10 * np.exp(-de / 0.012))[:, None]
        # 측맥 (끝으로 가늘어짐은 근사: 중륵에서 멀수록 얇게)
        wv = 0.0055 * (1 - np.clip(ax / 0.4, 0, 0.7))
        vm = np.clip(1 - dv / wv, 0, 1) ** 0.7
        col = col * (1 - vm[:, None]) + L3(vein) * vm[:, None]
        wm = 0.011 * (1 - 0.65 * np.clip(P[:, 1], 0, 1))
        mm = np.clip(1 - dm / wm, 0, 1) ** 0.6 * (P[:, 1] < 0.97) * (P[:, 1] > -0.09)
        col = col * (1 - mm[:, None]) + L3(mid) * mm[:, None]
        # 바깥: 가장 가까운 색 번짐 방지용으로 기본색
        col[~ins & (mm < 0.1)] = b * 0.95
        return col.reshape(X.shape + (3,))
    atlas.paint(rect, fn)
    return uvr

def leaf_template(atlas, seed, fill=0.065, tol=0.0018, mx=0.026):
    rng = np.random.default_rng(seed)
    d = leaf_outline(rng, tol, mx)
    V, lp, sz, P2 = organ(d['poly'], d['veins'], fill=fill, margin=0.55, zfn=lambda P: leaf_z(P, rng, d), rng=rng)
    uvr = make_leaf_tile(atlas, d)
    x0, x1, y0, y1 = BOX
    uv = np.stack([uvr[0] + (P2[:, 0] - x0) / (x1 - x0) * (uvr[2] - uvr[0]), uvr[1] + (P2[:, 1] - y0) / (y1 - y0) * (uvr[3] - uvr[1])], 1)
    # 엽병(짧음): 사각 기둥, 중륵 색
    pl = 0.05; pr = 0.0075; nb = len(V)
    ring = lambda yy, zz, r: [(-r, yy, zz), (0, yy, zz - r), (r, yy, zz), (0, yy, zz + r)]
    zb = V[np.argmin(np.abs(P2[:, 0]) + np.abs(P2[:, 1])), 2]
    PV = np.array(ring(-pl, zb - 0.012, pr * 1.1) + ring(0.004, zb, pr))
    plp = []
    for j in range(4): plp += [nb + j, nb + (j + 1) % 4, nb + 4 + (j + 1) % 4, nb + 4 + j]
    plp += [nb + 3, nb + 2, nb + 1, nb + 0]
    puv = np.tile([uvr[0] + (0 - x0) / (x1 - x0) * (uvr[2] - uvr[0]), uvr[1] + (0.02 - y0) / (y1 - y0) * (uvr[3] - uvr[1])], (8, 1))
    V = np.concatenate([V, PV]); lp = np.concatenate([lp, plp]); sz = np.concatenate([sz, [4] * 5]); uv = np.concatenate([uv, puv])
    N = vnormals(V, lp, sz)
    # 원점 = 엽병 끝
    V = V - np.array([0, -pl, zb - 0.012])
    return dict(V=V, lp=lp, sz=sz, uv=uv, N=N, outline=d['poly'], ntri=int((sz - 2).sum()))

# ==================================================================== 수형 (공간 식민 알고리즘)
# 특징 체크: 짧고 굵은 줄기가 낮게(1.5~2m) 갈라짐, 굵은 주지가 넓게 퍼지며 구불구불(지그재그),
# 수관은 넓은 돔 + 덩어리별 굴곡, 잎은 당년지 끝에 4~7장 모여 남(정아 주변 밀집), 뿌리목 판근
from mathutils import kdtree

def scaffold(rng, trunk_h, CR, H, D, avoid=None):
    """골격(직접 설계): 짧고 굵은 줄기 → 낮은 분지 5개 주지(넓게 퍼짐, 꺾이며 구불) → 주지마다 1~2 부주지"""
    pos = []; par = []
    def walk(p0, d0, L, pidx, kink=0.35, droop=0.0, rise=0.0):
        p = np.array(p0, float); d = np.array(d0, float); d /= np.linalg.norm(d); last = pidx; s_ = 0.0; out = []
        nk = rng.uniform(0.35, 0.6)
        while s_ < L:
            if s_ > nk:   # 마디 꺾임(참나무 지그재그)
                d = d + rng.normal(0, kink, 3); d[2] += rise - droop * (s_ / L); d /= np.linalg.norm(d); nk += rng.uniform(0.35, 0.65)
            p = p + d * D; s_ += D
            if avoid is not None and avoid(p): break
            pos.append(p.copy()); par.append(last); last = len(pos) - 1; out.append(last)
        return out
    pos.append(np.array([0.0, 0, -0.25])); par.append(-1)
    tr = walk([0, 0, -0.25], [rng.normal(0, .05), rng.normal(0, .05), 1], trunk_h + 0.25, 0, kink=0.08)
    top = tr[-1]
    nl = 5; a0 = rng.uniform(0, 6.28)
    for k in range(nl):
        az = a0 + k * 6.283 / nl + rng.uniform(-.25, .25)
        el = np.radians([20, 30, 40, 50, 62][k] + rng.uniform(-6, 6))
        d = np.array([np.cos(az) * np.cos(el), np.sin(az) * np.cos(el), np.sin(el)])
        start = tr[-1 - int(rng.integers(0, 3))]
        L = CR * rng.uniform(0.72, 0.9) / max(0.5, np.cos(el))
        L = min(L, 3.6)
        limb = walk(pos[start], d, L, start, kink=0.3, droop=0.25 if el < np.radians(40) else 0.0, rise=0.05)
        for f in range(int(rng.integers(1, 3))):
            j = limb[int(len(limb) * rng.uniform(0.35, 0.75))]
            dd = d + rng.normal(0, 0.6, 3); dd[2] = abs(dd[2]) * 0.8 + 0.15
            walk(pos[j], dd, L * rng.uniform(0.4, 0.6), j, kink=0.35)
    return pos, par

def grow_oak(rng, H=6.5, CR=3.1, trunk_h=1.7, n_att=6000, D=0.1, di=1.1, dk=0.18, iters=160, avoid=None):
    # 수관: 덩어리(주지별) 타원체 합집합
    clumps = []
    for k in range(6):
        a = k * 2.39996 + rng.uniform(-.3, .3); r = rng.uniform(0.45, 0.8) * CR
        cz = rng.uniform(0.52, 0.8) * H
        clumps.append((np.array([np.cos(a) * r * 0.75, np.sin(a) * r * 0.75, cz]), np.array([rng.uniform(.5, .62) * CR] * 2 + [rng.uniform(.32, .42) * H])))
    clumps.append((np.array([0, 0, 0.78 * H]), np.array([0.55 * CR, 0.55 * CR, 0.32 * H])))
    A = []
    while len(A) < n_att:
        c, r = clumps[rng.integers(len(clumps))]
        p = rng.uniform(-1, 1, 3)
        if p @ p > 1: continue
        q = c + p * r
        if q[2] < trunk_h + 0.5: continue
        if avoid is not None and avoid(q): continue
        rr_ = np.hypot(q[0], q[1]) / CR; zz_ = (q[2] - (trunk_h + 0.6)) / (H - trunk_h - 0.6)
        if rr_ ** 2 + max(0, zz_ - 0.25) ** 2 / 0.75 ** 2 * 1.0 > 1.0: continue
        A.append(q)
    A = np.array(A)
    pos, par = scaffold(rng, trunk_h, CR, H, D, avoid)
    pos = [np.array(p) for p in pos]; par = list(par)
    alive = np.ones(len(A), bool)
    kd0 = kdtree.KDTree(len(pos))
    for i, q in enumerate(pos): kd0.insert(q, i)
    kd0.balance()
    for ai in range(len(A)):
        if kd0.find(A[ai])[2] < dk * 1.5: alive[ai] = False
    for it in range(iters):
        kd = kdtree.KDTree(len(pos))
        for i, q in enumerate(pos): kd.insert(q, i)
        kd.balance()
        acc = {}
        for ai in np.nonzero(alive)[0]:
            co, idx, dist = kd.find(A[ai])
            if dist < dk: alive[ai] = False; continue
            if dist > di: continue
            v = A[ai] - pos[idx]; v /= np.linalg.norm(v)
            acc.setdefault(idx, []).append(v)
        if not acc: break
        new = []
        for idx, vs in acc.items():
            d = np.sum(vs, 0); d /= np.linalg.norm(d) + 1e-9
            d = d + rng.normal(0, 0.32, 3) + np.array([0, 0, 0.06])      # 구불거림 + 약한 굴지성
            pp = pos[idx]
            hz = np.array([pp[0], pp[1], 0]); hzl = np.linalg.norm(hz)
            if hzl > 0.3: d += 0.12 * hz / hzl                         # 옆으로 퍼짐
            d /= np.linalg.norm(d)
            q = pos[idx] + d * D
            new.append((q, idx))
        for q, idx in new: pos.append(q); par.append(idx)
        # 제거 반경
        kd2 = kdtree.KDTree(len(new))
        for i, (q, _) in enumerate(new): kd2.insert(q, i)
        kd2.balance()
        for ai in np.nonzero(alive)[0]:
            if kd2.find_range(A[ai], dk): alive[ai] = False
        if not alive.any(): break
    pos = np.array(pos); par = np.array(par); par[0] = -1
    return pos, par, clumps

def pipe_radii(pos, par, r_tip=0.006, e=2.1):
    n = len(pos); ch = [[] for _ in range(n)]
    for i in range(1, n): ch[par[i]].append(i)
    r = np.zeros(n)
    for i in range(n - 1, -1, -1):
        r[i] = r_tip if not ch[i] else sum(r[c] ** e for c in ch[i]) ** (1 / e)
    return r, ch

def chains(par, ch):
    """가지 사슬: 분기마다 가장 굵은 자식은 이어가고 나머지는 새 사슬"""
    out = []; stack = [(0, None)]
    while stack:
        s, parent = stack.pop(); ch_ = [s] if parent is None else [parent, s]
        cur = s
        while True:
            kids = ch[cur]
            if not kids: break
            # 가장 많이 이어지는(굵은) 자식
            kids = sorted(kids, key=lambda k: -W[k])
            for k in kids[1:]: stack.append((k, cur))
            cur = kids[0]; ch_.append(cur)
        out.append(ch_)
    return out
W = None

BARK = L3('#6A6052')
def bark_rfn(base_flare=0.0):
    def f(t, a):
        # 세로 골(수피 균열) + 뿌리목 판근
        ridge = 1 + 0.035 * np.abs(np.sin(a * 9 + t * 3.0)) - 0.02
        return ridge
    return f

def build_oak(rng, origin, leafT, wood, twig, leaves, H=6.8, CR=3.4, trunk_h=1.7, leaf_len=0.11, iters=140, avoid=None, n_att=6000):
    global W
    pos, par, clumps = grow_oak(rng, H=H, CR=CR, trunk_h=trunk_h, iters=iters, avoid=avoid, n_att=n_att)
    CC = np.array([c for c, _ in clumps]) + np.asarray(origin, float)
    r, ch = pipe_radii(pos, par)
    W = r
    # 매끄럽게(지그재그 일부 유지): 부모-자식 평균 2회
    P = pos.copy()
    for _ in range(2):
        Q = P.copy()
        for i in range(1, len(P)):
            k = ch[i]
            if k: Q[i] = 0.5 * P[i] + 0.25 * P[par[i]] + 0.25 * np.mean(P[k], 0)
        P = Q
    P = P + np.asarray(origin, float)
    CH = chains(par, ch)
    nseg_w = 0
    for c in CH:
        pts = P[c]; rr = r[c]
        if len(c) < 2: continue
        if rr.max() < 0.004: continue
        # 줄기 뿌리목 판근
        if c[0] == 0:
            zz = pts[:, 2] - origin[2]
            flare = 1 + 1.1 * np.exp(-np.clip(zz + 0.2, 0, None) / 0.28)
            rr = rr * flare
            def rf(t, a, zz=zz):
                k = np.clip(1 - (zz[(t[:, 0] * (len(zz) - 1)).astype(int)] + 0.2) / 0.6, 0, 1)[:, None]
                return (1 + 0.035 * np.abs(np.sin(a * 9 + t * 3))) * (1 + 0.35 * k * (np.cos(a * 5 + 0.7) ** 4))
            tube(wood, pts, rr, BARK, seg=20, rfn=rf, cen=True); nseg_w += 1
        elif rr[0] > 0.03:
            tube(wood, pts, rr, BARK, seg=12, rfn=lambda t, a: 1 + 0.03 * np.abs(np.sin(a * 7 + t * 4)), cen=True); nseg_w += 1
        else:
            seg = 6 if rr[0] > 0.012 else 4
            tube(twig, pts, np.maximum(rr, 0.004), BARK * 1.1, seg=seg)
    # 지표 노출 뿌리
    for k in range(6):
        a = k / 6 * 6.283 + rng.uniform(-.3, .3); L_ = rng.uniform(.7, 1.3)
        o = np.asarray(origin, float)
        pts = np.array([o + [np.cos(a) * 0.1, np.sin(a) * 0.1, 0.05], o + [np.cos(a) * L_ * .45, np.sin(a) * L_ * .45, -0.04], o + [np.cos(a) * L_, np.sin(a) * L_, -0.18]])
        tube(wood, pts, np.array([0.13, 0.07, 0.02]) * (r[0] / 0.3), BARK, seg=10, cen=True)
    # ---------------- 잎: 끝눈 주변 당년지 + 잎 모임
    tips = [i for i in range(len(P)) if not ch[i]]
    LP, LR, LUP, LS, LC, LN = [], [], [], [], [], []
    cen = np.asarray(origin, float) + [0, 0, H * 0.62]
    def shoot(base, sdir, n_leaf, length):
        sdir = sdir / np.linalg.norm(sdir)
        pts = np.array([base + sdir * length * t + np.array([0, 0, 0.02 * t * t]) for t in np.linspace(0, 1, 3)])
        tube(twig, pts, np.array([0.0035, 0.003, 0.0025]), L3('#7A6A4E'), seg=4, cap=False)
        tip = pts[-1]
        perp = np.cross(sdir, [0, 0, 1.0]); perp /= np.linalg.norm(perp) + 1e-9; perp2 = np.cross(sdir, perp)
        a0 = rng.uniform(0, 6.283)
        for j in range(n_leaf):
            a = a0 + j * 2.513                             # 2/5 엽서(144°)
            back = (n_leaf - 1 - j) / max(1, n_leaf - 1)    # 아래쪽 잎일수록 약간 아래 마디
            lp = tip - sdir * (0.012 * j + 0.0 * back)
            rd = np.cos(a) * perp + np.sin(a) * perp2
            yd = rd * 0.85 + sdir * 0.55 + np.array([0, 0, -0.18 - 0.1 * rng.random()])
            out = lp - cen; out /= np.linalg.norm(out)
            up = np.array([0, 0, 1.0]) * 1.0 + out * 0.45 + rng.normal(0, 0.18, 3)  # 잎면은 빛(위·바깥) 쪽
            LP.append(lp); LR.append(yd); LUP.append(up); LS.append(leaf_len * rng.uniform(0.75, 1.15))
            hi = np.clip((lp[2] - origin[2]) / H, 0, 1) * 0.5 + 0.5 * np.clip(out @ np.array([-0.4, -0.5, 0.75]), -1, 1) * 0.5 + 0.25 + rng.uniform(-.12, .12)
            cc = CC[np.argmin(np.linalg.norm(CC - lp, axis=1))]; on = lp - cc; on /= np.linalg.norm(on) + 1e-9
            LC.append(hi); LN.append(on * 0.7 + out * 0.3)
    for i in tips:
        d = P[i] - P[par[i]]; d /= np.linalg.norm(d) + 1e-9
        out = P[i] - cen; out /= np.linalg.norm(out)
        for s in range(rng.integers(2, 4)):
            sd = d * 0.6 + out * 0.5 + rng.normal(0, 0.35, 3); sd[2] = abs(sd[2]) * 0.6 + 0.05
            shoot(P[i], sd, int(rng.integers(4, 8)), rng.uniform(0.04, 0.12))
        # 한 마디 아래 곁눈 당년지
        j = par[i]
        if rng.random() < 0.7 and r[j] < 0.012:
            sd = out * 0.7 + rng.normal(0, 0.4, 3); sd[2] = abs(sd[2]) * 0.5
            shoot(P[j], sd, int(rng.integers(3, 6)), rng.uniform(0.03, 0.08))
    LP = np.array(LP); n = len(LP)
    R = frames_from(np.array(LR), up=np.array(LUP), roll=rng.normal(0, 0.25, n))
    lc = np.clip(np.array(LC), 0, 1)
    shade = L3('#3E5A2E'); mid_ = L3('#FFFFFF'); sun_ = L3('#FFF6C0')
    tint = np.where(lc[:, None] < 0.5, shade / L3('#5B7633') * (1 - lc[:, None] * 2) + mid_ * lc[:, None] * 2, mid_ * (2 - lc[:, None] * 2) + sun_ * (lc[:, None] * 2 - 1) * 1.25)
    tint = np.clip(tint * rng.uniform(0.94, 1.06, (n, 1)), 0, 2)
    tv = rng.integers(0, len(leafT), n)
    for k, T in enumerate(leafT):
        m = tv == k
        if m.any(): instance(leaves, T, LP[m], R[m], np.array(LS)[m], tint[m], nrm_dir=np.array(LN)[m], nrm_w=0.85)
    return dict(nodes=len(P), tips=len(tips), leaves=n, trunk_r=r[0])
