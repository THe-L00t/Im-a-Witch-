# 2D SDF 도구 + 마칭스퀘어 외곽 추출
import numpy as np
def capsule(P, a, b, ra, rb):
    a = np.asarray(a, float); b = np.asarray(b, float); ba = b - a; pa = P - a
    h = np.clip((pa @ ba) / (ba @ ba + 1e-12), 0, 1)
    return np.linalg.norm(pa - h[:, None] * ba, axis=1) - (ra + (rb - ra) * h)
def disk(P, c, r): return np.linalg.norm(P - np.asarray(c, float), axis=1) - r
def smin(a, b, k):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1); return b * (1 - h) + a * h - k * h * (1 - h)
def smax(a, b, k): return -smin(-a, -b, k)

def contour(fn, box, res):
    x0, x1, y0, y1 = box
    xs = np.arange(x0, x1 + res, res); ys = np.arange(y0, y1 + res, res)
    X, Y = np.meshgrid(xs, ys); F = fn(np.stack([X.ravel(), Y.ravel()], 1)).reshape(X.shape)
    ny, nx = F.shape; IN = F < 0
    def pt(key):
        k, i, j = key
        if k == 'h': a, b = F[i, j], F[i, j + 1]; t = a / (a - b); return (xs[j] + t * res, ys[i])
        a, b = F[i, j], F[i + 1, j]; t = a / (a - b); return (xs[j], ys[i] + t * res)
    adj = {}
    def link(e1, e2):
        adj.setdefault(e1, []).append(e2); adj.setdefault(e2, []).append(e1)
    c = IN[:-1, :-1] * 1 + IN[:-1, 1:] * 2 + IN[1:, 1:] * 4 + IN[1:, :-1] * 8
    for i, j in zip(*np.nonzero((c > 0) & (c < 15))):
        cc = c[i, j]
        B = ('h', i, j); R = ('v', i, j + 1); T = ('h', i + 1, j); L = ('v', i, j)
        segs = {1: [(L, B)], 2: [(B, R)], 3: [(L, R)], 4: [(R, T)], 5: [(L, T), (B, R)], 6: [(B, T)], 7: [(L, T)],
                8: [(T, L)], 9: [(T, B)], 10: [(T, R), (L, B)], 11: [(T, R)], 12: [(R, L)], 13: [(R, B)], 14: [(B, L)]}[cc]
        for s in segs: link(*s)
    seen = set(); loops = []
    for e in adj:
        if e in seen: continue
        loop = [e]; seen.add(e); prev = None; cur = e
        while True:
            nx_ = [n for n in adj[cur] if n != prev and n not in seen]
            if not nx_: break
            prev, cur = cur, nx_[0]; seen.add(cur); loop.append(cur)
        loops.append(np.array([pt(k) for k in loop]))
    L = max(loops, key=len)
    ar = 0.5 * np.sum(L[:, 0] * np.roll(L[:, 1], -1) - np.roll(L[:, 0], -1) * L[:, 1])
    return L if ar > 0 else L[::-1]

def simplify_closed(L, tol, mx):
    from lib4 import adaptive
    k = int(np.argmin(L[:, 1]))  # 시작점 = 맨 아래
    L = np.roll(L, -k, 0); m = int(np.argmax(L[:, 1]))
    A = adaptive(L[:m + 1], tol); B = adaptive(np.concatenate([L[m:], L[:1]]), tol)
    S = np.concatenate([A, B[1:-1]])
    out = []
    for a, b in zip(S, np.roll(S, -1, 0)):
        n = int(np.ceil(np.linalg.norm(b - a) / mx))
        for j in range(n): out.append(a + (b - a) * j / n)
    return np.array(out)
