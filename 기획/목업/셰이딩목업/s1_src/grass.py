# 초지 벼과 — 풀잎(최소 단위) · 분얼(포기) · 이삭 · 골풀
# 풀잎 체크: 잎몸은 거의 평행한 폭으로 가다 끝 25%에서만 좁아짐(보트형 끝), 가운데 주맥 따라 V자로 접힘,
# 엽초(잎집)에서 나와 아래로 갈수록 곧고 끝으로 갈수록 중력으로 처짐(곡률 증가), 약간 비틀림,
# 잎은 분얼마다 좌우 2열 어긋나기(180°), 바깥 잎일수록 더 눕고 길다, 묵은 잎은 마르고 갈색
import numpy as np, math
from lib4 import *

def blade_mesh(P, head, th0, bend, L, W, twist, c_base, c_mid, c_tip, S=9, uvr=None, keel=0.28, thick=0.0012):
    """P(N,3) 시작점, head 방위각, th0 시작 기울기(수직=0), bend 처짐 세기, L 길이, W 폭"""
    N = len(P)
    s = (np.linspace(0, 1, S + 1) ** 0.85)[None, :]                 # 끝으로 갈수록 촘촘
    # 기울기 각: 처음 th0, 길이 따라 bend*s^1.6 만큼 증가(처짐)
    th = th0[:, None] + bend[:, None] * s ** 1.6
    ds = np.diff(s, axis=1) * L[:, None]
    thm = 0.5 * (th[:, 1:] + th[:, :-1])
    dz = np.cos(thm) * ds; dr = np.sin(thm) * ds
    z = np.concatenate([np.zeros((N, 1)), np.cumsum(dz, 1)], 1); r = np.concatenate([np.zeros((N, 1)), np.cumsum(dr, 1)], 1)
    ch, sh = np.cos(head)[:, None], np.sin(head)[:, None]
    C = np.stack([P[:, 0:1] + r * ch, P[:, 1:2] + r * sh, P[:, 2:3] + z], -1)          # 중심선 (N,S+1,3)
    # 폭: 평행 → 끝 25%에서 좁아짐, 밑동은 잎집 쪽으로 살짝 좁음
    w = W[:, None] * (1 - np.clip((s - 0.72) / 0.28, 0, 1) ** 1.6) * (0.75 + 0.25 * np.clip(s / 0.08, 0, 1))
    w[:, -1] = 0
    # 국소 좌표: 옆방향 e (수평, 진행 방향에 수직) + 비틀림, 법선 n
    tw = twist[:, None] * s
    ex = np.stack([-sh * np.cos(tw), ch * np.cos(tw), np.sin(tw) * np.ones_like(s)], -1)
    T = np.stack([np.sin(th) * ch, np.sin(th) * sh, np.cos(th)], -1)
    n = np.cross(T, ex); n /= np.linalg.norm(n, axis=-1, keepdims=True) + 1e-9
    hw = (w / 2)[..., None]; kd = (keel * w)[..., None]; tk = thick * (1 - s)[..., None] + 0.0003
    # 단면 4점: 왼가장자리, 윗면 중앙(골), 오른가장자리, 아랫면 용골
    Lft = C - ex * hw + n * kd * 0.35
    Top = C - n * kd * 0.15
    Rgt = C + ex * hw + n * kd * 0.35
    Bot = C - n * (kd * 0.15 + tk)
    V = np.stack([Lft, Top, Rgt, Bot], 2).reshape(N, -1, 3)        # (N,(S+1)*4,3)
    lp = []; sz = []
    for k in range(S):
        for a, b in ((0, 1), (1, 2), (2, 3), (3, 0)):
            lp += [k * 4 + a, k * 4 + b, (k + 1) * 4 + b, (k + 1) * 4 + a]; sz.append(4)
    lp += [3, 2, 1, 0]; sz.append(4)
    nv = (S + 1) * 4; lp = np.array(lp); sz = np.array(sz)
    loops = (lp[None, :] + (np.arange(N) * nv)[:, None]).ravel(); sizes = np.tile(sz, N)
    # 색: 밑(창백) → 중간 → 끝
    sv = np.repeat(s[0], 4)[None, :, None]
    cb, cm, ct = c_base[:, None, :], c_mid[:, None, :], c_tip[:, None, :]
    col = np.where(sv < 0.18, cb + (cm - cb) * (sv / 0.18), cm + (ct - cm) * ((sv - 0.18) / 0.82))
    uv = None
    if uvr is not None:
        u0, v0, u1, v1 = uvr
        uu = np.tile(np.array([0.0, 0.5, 1.0, 0.5]), S + 1); vv = np.repeat(s[0], 4)
        uv = np.tile(np.stack([u0 + (u1 - u0) * uu, v0 + (v1 - v0) * vv], 1), (N, 1))
    return V.reshape(-1, 3), loops, sizes, col.reshape(-1, 3), uv

def grass_tile(atlas):
    """풀잎 텍스처: 가운데 밝은 주맥 + 평행맥(옅게), 가장자리 살짝 밝게"""
    uvr, rect = atlas.alloc()
    def fn(X, Y):
        x = X; c = np.ones(X.shape + (3,))
        mid = np.exp(-((x - 0.5) / 0.035) ** 2) * 0.22
        par = 0.045 * (np.cos(x * np.pi * 14) * 0.5 + 0.5)
        edge = np.exp(-(np.minimum(x, 1 - x) / 0.05) ** 2) * 0.10
        f = 1 + mid + edge - par
        return c * f[..., None] * np.array([0.98, 1.0, 0.92])
    atlas.paint(rect, fn); return uvr

# ---------------------------------------------------------------- 포기(분얼군)
GREENS = dict(
    rye=(('#8E9F5C', '#5F7E34', '#8FAA4E')),       # 호밀풀: 윤기, 짙은 초록
    poa=(('#97A666', '#6A8A3C', '#A3B860')),       # 왕포아풀: 중간 초록, 보트형 끝
    fes=(('#8F9A68', '#66804A', '#9AAE6C')),       # 김의털: 가늘고 청록빛
)
DRY = ('#B9A57A', '#C7B285', '#D6C39A')

def tussock(rng, c, height, kind, out, dry_frac=0.08, n_till=None):
    """c: 중심(x,y,z) / height: 대표 잎 길이 / out: dict of lists"""
    if n_till is None: n_till = int(rng.integers(5, 12))
    pal = GREENS[kind]
    W0 = dict(rye=0.0042, poa=0.0035, fes=0.0012)[kind]
    for t in range(n_till):
        rr = abs(rng.normal(0, 0.018 if kind != 'fes' else 0.012)); a = rng.uniform(0, 6.283)
        base = np.array([c[0] + np.cos(a) * rr, c[1] + np.sin(a) * rr, c[2]])
        h0 = rng.uniform(0, 6.283)                                 # 분얼의 2열 면 방향
        nl = int(rng.integers(2, 5))
        lean = 0.12 + rr * 6                                       # 바깥 분얼일수록 기울어짐
        for k in range(nl):
            hd = h0 + (k % 2) * np.pi + rng.normal(0, 0.35) + a * 0.3
            age = (nl - 1 - k) / max(1, nl - 1)                    # 0: 가장 어린(안쪽) 잎
            Lk = height * rng.uniform(0.7, 1.1) * (0.75 + 0.35 * age)
            th0 = lean + 0.1 + 0.35 * age + rng.uniform(0, 0.15)
            bend = rng.uniform(0.35, 0.8) + 0.5 * age + (0.4 if kind == 'rye' else 0.0)
            if kind == 'fes': bend *= 0.55; th0 *= 0.7
            z0 = c[2] + 0.004 + (1 - age) * rng.uniform(0.005, 0.02)
            dry = rng.random() < dry_frac * (0.5 + age)
            out['P'].append([base[0], base[1], z0]); out['head'].append(hd); out['th0'].append(th0); out['bend'].append(bend)
            out['L'].append(Lk); out['W'].append(W0 * rng.uniform(0.85, 1.2)); out['tw'].append(rng.normal(0, 0.6))
            if dry:
                cb, cm, ct = (L3(h) for h in DRY)
            else:
                cb, cm, ct = (L3(h) * rng.uniform(0.92, 1.06) for h in pal)
            out['cb'].append(cb); out['cm'].append(cm); out['ct'].append(ct)

def new_out(): return {k: [] for k in ('P', 'head', 'th0', 'bend', 'L', 'W', 'tw', 'cb', 'cm', 'ct')}
def flush(mb, out, uvr, S=9):
    if not out['P']: return 0
    A = {k: np.array(v, float) for k, v in out.items()}
    V, lp, sz, col, uv = blade_mesh(A['P'], A['head'], A['th0'], A['bend'], A['L'], A['W'], A['tw'], A['cb'], A['cm'], A['ct'], S=S, uvr=uvr)
    mb.add(V, lp, sz, col, None, uv); return len(A['P'])

# ---------------------------------------------------------------- 이삭
def culm(mb, rng, base, h, kind, uv_stem):
    """kind: 'lolium' 수상(소수가 줄기 양쪽에 납작하게 어긋남) / 'agrostis' 원추(가는 가지 층층, 끝에 작은 소수)"""
    a = rng.uniform(0, 6.283); lean = rng.uniform(0.04, 0.12)
    t = np.linspace(0, 1, 8)
    pts = np.stack([base[0] + np.cos(a) * lean * h * t ** 2, base[1] + np.sin(a) * lean * h * t ** 2, base[2] + h * t], 1)
    tube(mb, pts, np.linspace(0.0016, 0.0009, 8), L3('#93A162'), seg=4, uvx=uv_stem)
    top = pts[-1]; ax = pts[-1] - pts[-2]; ax /= np.linalg.norm(ax)
    side = np.cross(ax, [0, 0, 1.0]); side /= np.linalg.norm(side) + 1e-9; nrm = np.cross(side, ax)
    sp = []
    if kind == 'lolium':
        L_ = h * rng.uniform(0.18, 0.26); n = int(rng.integers(10, 16))
        spts = np.array([top + ax * L_ * u + side * 0.002 * np.sin(u * 40) for u in np.linspace(0, 1, 6)])
        tube(mb, spts, np.linspace(0.0011, 0.0007, 6), L3('#9DAA68'), seg=4, uvx=uv_stem)
        for k in range(n):
            u = (k + 0.5) / n; p = top + ax * L_ * u; sd = 1 if k % 2 else -1
            d = ax * 0.85 + side * sd * 0.5
            sp.append((p, d, 0.012 * (1 - 0.3 * u), 0.0042, L3('#A9B474') * rng.uniform(.92, 1.05)))
    else:
        L_ = h * rng.uniform(0.22, 0.32); nw = 5
        for k in range(nw):
            u = k / nw; p0 = top - ax * L_ * 0.05 + ax * L_ * u
            for b in range(int(rng.integers(3, 6))):
                ang = rng.uniform(0, 6.283); bl = L_ * (0.42 * (1 - u) + 0.08)
                d = ax * 0.55 + (np.cos(ang) * side + np.sin(ang) * nrm) * 0.8; d /= np.linalg.norm(d)
                bp = np.array([p0 + d * bl * v + np.array([0, 0, -0.15 * bl * v * v]) for v in np.linspace(0, 1, 4)])
                tube(mb, bp, np.array([0.0006, 0.0005, 0.0004, 0.0003]), L3('#A89A78'), seg=3, cap=False)
                for v in (0.55, 0.8, 1.0):
                    q = p0 + d * bl * v + np.array([0, 0, -0.15 * bl * v * v])
                    sp.append((q, d + rng.normal(0, .3, 3), 0.0035, 0.0012, L3('#B79F86') * rng.uniform(.9, 1.1)))
    return sp

SPIKELET = None
def spikelet_tmpl():
    """납작한 소수: 양끝 뾰족한 렌즈형 닫힌 메시"""
    n = 6; t = np.linspace(0, 1, n + 1)
    w = np.sin(np.pi * t) ** 0.8 * 0.5
    V = [[0, 0, 0]]
    for i in range(1, n):
        V += [[-w[i], t[i], 0], [0, t[i], 0.25 * w[i]], [w[i], t[i], 0], [0, t[i], -0.25 * w[i]]]
    V += [[0, 1, 0]]
    V = np.array(V, float); lp = []; sz = []
    for j in range(4): lp += [0, 1 + (j + 1) % 4, 1 + j]; sz.append(3)
    for i in range(n - 2):
        b = 1 + i * 4
        for j in range(4): lp += [b + j, b + (j + 1) % 4, b + 4 + (j + 1) % 4, b + 4 + j]; sz.append(4)
    e = len(V) - 1; b = 1 + (n - 2) * 4
    for j in range(4): lp += [b + j, b + (j + 1) % 4, e]; sz.append(3)
    return dict(V=V, lp=np.array(lp), sz=np.array(sz), uv=np.zeros((len(V), 2)))

def flush_spikelets(mb, sp, uvc):
    if not sp: return
    T = spikelet_tmpl(); T['uv'] = np.tile(uvc, (len(T['V']), 1))
    P = np.array([s[0] for s in sp]); D = np.array([s[1] for s in sp])
    R = frames_from(D); Ls = np.array([s[2] for s in sp]); Ws = np.array([s[3] for s in sp])
    # 비등방 크기: 길이 Ls, 폭 Ws → 템플릿 x 를 Ws/Ls 로
    T2 = dict(T);
    for grp in np.unique(np.round(Ws / Ls, 2)):
        m = np.round(Ws / Ls, 2) == grp
        T2 = dict(T); T2['V'] = T['V'] * np.array([grp, 1, grp])
        instance(mb, T2, P[m], R[m], Ls[m], np.array([s[4] for s in sp])[m])

# ---------------------------------------------------------------- 골풀(Juncus effusus): 둥근 줄기 다발, 옆으로 붙은 갈색 꽃차례
def rush(mb, rng, c, uv_stem):
    sp = []
    for k in range(int(rng.integers(35, 60))):
        rr = abs(rng.normal(0, 0.03)); a = rng.uniform(0, 6.283)
        b = np.array([c[0] + np.cos(a) * rr, c[1] + np.sin(a) * rr, c[2] - 0.01])
        h = rng.uniform(0.45, 0.85); lean = 0.05 + rr * 4 + rng.uniform(0, 0.12)
        t = np.linspace(0, 1, 9)
        pts = np.stack([b[0] + np.cos(a) * lean * h * t ** 1.8, b[1] + np.sin(a) * lean * h * t ** 1.8, b[2] + h * t * (1 - 0.15 * lean * t)], 1)
        col = np.array([L3('#A89C6A') * (1 - u) + L3('#4E6B33') * u if u < 0.12 else L3('#4E6B33') * (1 - u) + L3('#7E9A52') * u for u in t])
        tube(mb, pts, np.linspace(0.0024, 0.0006, 9), col, seg=5, uvx=uv_stem)
        if rng.random() < 0.35:   # 꽃차례: 줄기 위 2/3 지점 옆으로
            i = 5; p = pts[i]; ax = pts[i + 1] - pts[i]; ax /= np.linalg.norm(ax)
            sd = np.cross(ax, [0, 0, 1.0]); sd /= np.linalg.norm(sd) + 1e-9
            for q in range(int(rng.integers(8, 16))):
                d = sd * rng.uniform(0.3, 1) + ax * rng.uniform(-0.2, 0.6) + rng.normal(0, .3, 3)
                sp.append((p + d * 0.012, d, 0.004, 0.002, L3('#8A6E48') * rng.uniform(.85, 1.1)))
    return sp
