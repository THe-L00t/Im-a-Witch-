# make_brush_strokes.py — 실제 붓 자국으로 붓 자국 텍스처 후보를 만든다.  →  Assets/Textures/BrushStrokes/
#   python tools/make_brush_strokes.py paint <받아 둔 그림 폴더>      그림에서 잘라 낸다    → stroke_NN.png
#   python tools/make_brush_strokes.py pack  <grunge_brushes.zip>     붓 자국 묶음을 바꾼다 → grunge_NNN.png, splatters/grunge_NNN.png
# 둘 다 512x256 흑백 (흰색 = 물감, 붓 자국은 가로로 누움)이고, 목록(list_*.md)과 묶음 그림(_overview_*.png)을 같이 쓴다.
#
# ── paint ──
# 재료: 위키미디어 공용에 화가 Fons Heijnsbroek가 CC0로 올린 구아슈·수채 그림 7장 (SOURCES). 흰 종이 위에 굵은 붓 자국이 하나씩 보인다.
#       그림은 저장소에 넣지 않는다. 각 그림의 1920픽셀 판을 SOURCES의 주소에서 받아 <키>.png (또는 .jpg)로 한 폴더에 둔다.
#       위키미디어는 요청이 잦으면 막는다 — 한 장에 8초쯤 간격을 두고 받는다.
# 방법: 붓 자국마다 축(시작점 → 끝점)과 반폭을 그림 위에서 손으로 짚었다 (STROKES). 그 틀을 가로로 눕혀 잘라 내고,
#       종이색에서 붓 자국 색으로 얼마나 갔는지를 "물감이 덮은 정도"로 삼는다. 색이 다른 옆 붓 자국은 걸러 낸다.
#       붓 자국이 다른 붓 자국과 이어져 끝이 없는 쪽은, 그 붓 자국의 결을 따라 붓이 들린 것처럼 다듬는다 (목록에 표시).
# 값:   흰색 = 물감, 검정 = 빈 곳. 붓 자국은 가로로 누워 있다. 색은 없다 (색은 셰이더가 재질에서 정한다).
import os
import sys
from urllib.parse import quote
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

Image.MAX_IMAGE_PIXELS = None
TW, TH, FIT_W, FIT_H = 512, 256, 480, 216     # 타일 크기, 타일 안에서 붓 자국이 차지하는 최대 크기
COMMONS = "https://commons.wikimedia.org/wiki/File:"
ARTIST, LICENSE = "Fons Heijnsbroek", "CC0 1.0"

# 키 → (그림 이름, 위키미디어 공용 파일 이름). 라이선스는 2026-12-14에 공용의 파일 정보(API)에서 CC0로 확인했다.
SOURCES = {
    "s01": ("Basic Quin (2004)", "'Basic Quin' - abstract gouache painting on paper with turning brush strokes and paint texture, created by Dutch artist Fons Heijnsbroek in 2004.png"),
    "s03": ("Color Signs 7. (2004)", "'Color Signs 7.' - abstract gouache painting on paper with brushstrokes and paint texture, created by Dutch artist Fons Heijnsbroek in 2004.png"),
    "s10": ("Locking Sign (2004)", "'Locking Sign' - abstract gouache painting on paper with brush strokes & paint textures, by Dutch artist Fons Heijnsbroek in 2004.png"),
    "s13": ("Signs 1. (2004)", "'Signs 1.' - abstract gouache painting on paper with brushstrokes and paint texture, created by Dutch artist Fons Heijnsbroek in 2004.png"),
    "s14": ("Signs 2. (2004)", "'Signs 2.' - abstract gouache painting on paper with brush strokes and paint texture, created by Dutch artist Fons Heijnsbroek in 2004.png"),
    "s17": ("Togetherly 3. (2003)", "'Togetherly 3.' - abstract gouache painting on paper in color shapes with brush strokes and paint texture, created by Dutch artist Fons Heijnsbroek in 2003.png"),
    "s21": ("Kitgen 8. (2008)", "Kitgen 8.' - small abstract watercolor painting with brush stroke textures & layers, painted by Dutch artist Fons Heijnsbroek in 2008 - abstract gouache. Free art image in high TIFF resolution.tif"),
}

# (그림, 자리 이름, x0, y0, x1, y1, 반폭, 시작 쪽을 다듬는가, 끝 쪽을 다듬는가) — 좌표는 1920픽셀 판 기준
STROKES = [
    ("s10", "파랑 위",        722,  215,  861,  869,  80, False, False),
    ("s10", "파랑 아래",      922, 1265, 1030, 1854,  90, False, False),
    ("s10", "적갈색",        1140,  570, 1475, 1765, 125, True,  False),
    ("s10", "빨강",           490,  365,  520, 1430, 135, False, True),
    ("s10", "짙은 초록 왼쪽",  560,  385,  698, 1035,  80, False, True),
    ("s10", "짙은 초록 아래", 1100, 1165, 1218, 1740,  80, True,  False),
    ("s17", "초록 가로",      402, 1153,  735, 1168,  55, True,  True),
    ("s01", "검정 비스듬",   1150,  505, 1590, 1310, 110, True,  False),
    ("s01", "검정 세로",     1095,  325, 1085, 1460, 105, False, False),
    ("s01", "노랑 마른 붓",  1525,  140, 1560,  560,  95, False, True),
    ("s01", "파랑 고리 옆",   862,  500,  905, 1310,  85, True,  True),
    ("s21", "검정 위",        432,  330,  565,  960,  95, False, True),
    ("s21", "검정 아래",      995, 1480,  705, 2195, 135, True,  False),
    ("s21", "분홍",           870, 1640,  395, 2075, 140, True,  False),
    ("s03", "검정 가는 선",  1295,  275, 1725,  870,  55, True,  True),
    ("s03", "검정 꼬리",     1050,  920, 1405, 1138,  48, True,  False),
    ("s13", "파랑 왼쪽",      285,  430,  430, 1120,  58, False, True),
    ("s14", "노랑 가는 선",   775,  498, 1262,  345,  42, True,  True),
    ("s14", "검정 쓸기",      865, 1085, 1660,  988,  78, True,  False),
]


def oklab(rgb):
    c = np.where(rgb <= 0.04045, rgb / 12.92, ((rgb + 0.055) / 1.055) ** 2.4)
    l = 0.4122214708 * c[..., 0] + 0.5363325363 * c[..., 1] + 0.0514459929 * c[..., 2]
    m = 0.2119034982 * c[..., 0] + 0.6806995451 * c[..., 1] + 0.1073969566 * c[..., 2]
    s = 0.0883024619 * c[..., 0] + 0.2817188376 * c[..., 1] + 0.6299787005 * c[..., 2]
    l, m, s = np.cbrt(l), np.cbrt(m), np.cbrt(s)
    return np.stack([0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
                     1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
                     0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s], axis=-1)


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def soft_noise(n, cell, rng):
    k = max(2, int(np.ceil(n / max(cell, 1.0))) + 2)
    return np.interp(np.arange(n) / max(cell, 1.0), np.arange(k), rng.random(k))


def band_noise(n, lo, hi, rng):
    # 붓털 한 줄 = 폭이 제각각인 띠 하나. 띠 안에서는 값이 같다 (끝이 삼각 톱니가 아니라 줄마다 끊긴 모양이 된다)
    out, i = np.empty(n), 0
    while i < n:
        w = max(2, int(rng.uniform(lo, hi)))
        out[i:i + w] = rng.random()
        i += w
    return ndimage.gaussian_filter1d(out, 0.7)


def end_fade(cov, hw, at_start, rng):
    # 이어진 붓 자국을 자른 쪽 끝을 붓이 들린 것처럼 다듬는다: 붓털 줄마다 끊기는 자리가 다르고, 끊기기 전에 군데군데 빈다.
    # 물감이 짙은 줄일수록 끝까지 간다 (그 붓 자국의 결을 따른다). 가장자리 줄은 먼저 끊긴다.
    h, w = cov.shape
    lf = min(int(hw * 1.8), w // 3)
    zone = cov[:, :lf] if at_start else cov[:, w - lf:]
    row = ndimage.gaussian_filter1d(zone.mean(axis=1), max(1.0, hw / 40))
    body = np.nonzero(row > 0.25 * row.max())[0]
    if len(body) < 4:
        return cov
    mid, half = (body[0] + body[-1]) / 2, max((body[-1] - body[0]) / 2, 1.0)
    vc = np.clip(np.abs(np.arange(h) - mid) / half, 0, 1)
    real = (row - row.min()) / max(row.max() - row.min(), 1e-6)
    made = 0.4 * soft_noise(h, hw / 3.0, rng) + 0.6 * band_noise(h, hw / 30.0, hw / 7.0, rng)
    strength = np.clip(0.40 * real + 0.60 * made, 0, 1) * (0.30 + 0.70 * (1 - vc ** 2.5))
    start = lf * (1 - strength) ** 1.3                                   # 줄마다 끊기는 자리
    u = np.arange(w, dtype=np.float32)[None, :]
    if not at_start:
        u = (w - 1) - u
    edge = smooth(0.0, 1.0, (u - start[:, None]) / max(hw * 0.07, 3))
    # 끊기기 전의 빈 자리: 붓 자국 방향으로 길쭉한 잡음을, 끝에 가까울수록 높은 문턱으로 자른다
    ch, cw = max(2, int(h / max(hw / 16, 1.5))), max(2, int(w / max(hw * 0.9, 8)))
    skip = ndimage.zoom(rng.random((ch, cw)), (h / ch, w / cw), order=1)[:h, :w]
    thr = 0.62 * np.clip(1 - (u - start[:, None]) / (lf * 0.55), 0, 1)
    return cov * edge * smooth(-0.04, 0.04, skip - thr)


def cut(lab, paper, stroke, rng):
    _, _, x0, y0, x1, y1, hw, fade_s, fade_e = stroke
    p0, p1 = np.array([x0, y0], float), np.array([x1, y1], float)
    length = np.linalg.norm(p1 - p0)
    du = (p1 - p0) / length
    dv = np.array([-du[1], du[0]])
    n, m = int(round(length)), int(round(hw * 2))
    uu, vv = np.meshgrid(np.arange(n) + 0.5, np.arange(m) + 0.5 - hw)
    px = p0[0] + du[0] * uu + dv[0] * vv
    py = p0[1] + du[1] * uu + dv[1] * vv
    patch = np.stack([ndimage.map_coordinates(lab[..., c], [py, px], order=1, mode="nearest") for c in range(3)], axis=-1)
    d = patch - paper
    dist = np.linalg.norm(d, axis=-1)
    core = (np.abs(vv) < hw * 0.35) & (uu > n * 0.25) & (uu < n * 0.75) & (dist > 12)
    scol = np.median(patch[core], axis=0)                                   # 붓 자국의 색
    axis = scol - paper
    alen = np.linalg.norm(axis)
    t = (d @ axis) / (alen * alen)                                          # 종이 0 → 붓 자국 색 1
    cosang = (d @ axis) / (dist * alen + 1e-6)
    resid = np.linalg.norm(d[..., 1:] - np.clip(t, 0, 1.3)[..., None] * axis[1:], axis=-1)   # 다른 색 물감
    tol = 7 + 0.15 * np.linalg.norm(axis[1:])
    gate = smooth(0.55, 0.85, cosang) * (1 - smooth(tol, tol * 1.6, resid))
    cov = np.clip(t / max(np.percentile(t[core], 80), 1e-3), 0, 1) * gate
    cov = np.clip((cov - 0.06) / 0.94, 0, 1)                                # 종이에 옅게 밴 물감은 뺀다
    cov *= smooth(0.0, 0.07, 1 - np.abs(vv) / hw)                           # 자른 틀의 위아래 가장자리
    # 몸통에서 떨어진 옅은 얼룩(밑칠, 옆 붓 자국의 가장자리)은 뺀다
    comp, k = ndimage.label(cov > 0.45)
    area = ndimage.sum(np.ones_like(comp), comp, index=np.arange(1, k + 1))
    keep = np.isin(comp, np.nonzero(area >= area.max() * 0.04)[0] + 1)
    ry, rx = max(2, int(hw * 0.16)), max(4, int(hw * 0.9))
    yy, xx = np.mgrid[-ry:ry + 1, -rx:rx + 1]
    near = ndimage.binary_dilation(keep, structure=(yy / ry) ** 2 + (xx / rx) ** 2 <= 1.0)
    cov = cov * np.clip(ndimage.gaussian_filter(near.astype(np.float32), 1.5) * 1.8, 0, 1)
    if fade_s:
        cov = end_fade(cov, hw, True, rng)
    if fade_e:
        cov = end_fade(cov, hw, False, rng)
    rows, cols = np.nonzero(cov > 0.06)
    return cov[rows.min():rows.max() + 1, cols.min():cols.max() + 1]


def load(src_dir, key):
    for ext in (".png", ".jpg", ".jpeg"):
        p = os.path.join(src_dir, key + ext)
        if os.path.exists(p):
            lab = oklab(np.asarray(Image.open(p).convert("RGB"), dtype=np.float32) / 255.0) * 100.0
            b = max(8, min(lab.shape[:2]) // 40)                             # 종이색 = 가장자리 띠의 중앙값
            border = np.concatenate([lab[:b].reshape(-1, 3), lab[-b:].reshape(-1, 3), lab[:, :b].reshape(-1, 3), lab[:, -b:].reshape(-1, 3)])
            return lab, np.median(border, axis=0)
    sys.exit("그림이 없다: %s (%s)" % (key, page_url(SOURCES[key][1])))


def page_url(fname):
    return COMMONS + quote(fname.replace(" ", "_"), safe="(),.-_")


def overview(paths, out_path, cols=4):
    cw, ch, lab = 384, 192, 22
    rows = (len(paths) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (cw + 8) + 8, rows * (ch + lab + 8) + 8), (58, 58, 62))
    dr = ImageDraw.Draw(sheet)
    for i, path in enumerate(paths):
        x, y = 8 + (i % cols) * (cw + 8), 8 + (i // cols) * (ch + lab + 8)
        im = Image.open(path).resize((cw, ch), Image.LANCZOS)
        sheet.paste(Image.merge("RGB", (im, im, im)), (x, y + lab))
        dr.text((x + 2, y + 4), os.path.basename(path), fill=(255, 226, 120))
    sheet.save(out_path, optimize=True)


def save_tile(cov, path):
    # 붓 자국을 타일 가운데에 맞춰 넣는다. 돌려주는 값 = 곱한 배율
    h, w = cov.shape
    s = min(FIT_W / w, FIT_H / h)
    tile = Image.fromarray((np.clip(cov, 0, 1) * 255 + 0.5).astype(np.uint8), "L").resize((max(1, round(w * s)), max(1, round(h * s))), Image.LANCZOS)
    canvas = Image.new("L", (TW, TH), 0)
    canvas.paste(tile, ((TW - tile.width) // 2, (TH - tile.height) // 2))
    canvas.save(path, optimize=True)
    return s


def paint(src_dir):
    cache, paths, lines = {}, [], []
    for i, stroke in enumerate(STROKES, 1):
        key = stroke[0]
        if key not in cache:
            cache = {key: load(src_dir, key)}
        cov = cut(*cache[key], stroke, np.random.default_rng(1000 + i))
        name = "stroke_%02d.png" % i
        s = save_tile(cov, os.path.join(OUT, name))
        paths.append(os.path.join(OUT, name))
        ends = {0: "양쪽 다 그림 그대로", 1: "한쪽 끝을 다듬음", 2: "양쪽 끝을 다듬음"}[int(stroke[7]) + int(stroke[8])]
        lines.append("| `%s` | %s | %s | %d × %d | %.2f | %s |" % (name, SOURCES[key][0], stroke[1], cov.shape[1], cov.shape[0], s, ends))
        print(name, stroke[1], cov.shape[1], "x", cov.shape[0])
    overview(paths, os.path.join(OUT, "_overview_stroke.png"))
    text = LIST_PAINT.format(count=len(paths), table="\n".join(lines), artist=ARTIST, license=LICENSE,
                             sources="\n".join("- **%s** — %s" % (title, page_url(fname)) for title, fname in SOURCES.values()))
    open(os.path.join(OUT, "list_stroke.md"), "w", encoding="utf-8", newline="\n").write(text)


# ── pack ──
# 재료: OpenGameArt "100 grunge brushstrokes and splatters set" (grunge_brushes.zip). 수채 붓 자국·얼룩을 스캔해 투명 배경 PNG로 만든 것 103장.
#       판이 둘 들어 있다: normal_opacity(원래), increased_opacity(불투명도를 올려 안이 하얗게 날아간 것). 물감의 짙고 옅음이 남은 원래 판을 쓴다.
# 방법: 알파 = 물감이 덮은 정도. 가장 짙은 곳이 흰색이 되게 밝기를 맞추고, 길쭉한 것은 가로로 눕힌다.
# 갈래: 붓 자국은 후보 폴더에, 얼룩·번짐·튄 자국은 splatters/ 에 둔다 (눈으로 보고 갈랐다).
PACK_PAGE = "https://opengameart.org/content/100-grunge-brushstrokes-and-splatters-set"
PACK_STROKES = set(range(0, 44)) | {75, 77}          # 붓 자국인 것. 나머지는 얼룩·번짐
PACK_DROPPED = {0, 18, 19, 30, 31}                   # 사용자가 후보에서 뺀 것 (2026-12-14). 다시 만들지 않는다


def lie_flat(cov, min_ratio):
    # 붓이 지나간 방향이 가로가 되게 돌린다. 돌려주는 값 = (돌린 그림, 돌린 각도)
    #   먼저 붓털 결의 방향을 본다 (밝기가 가장 덜 변하는 방향 = 결을 따르는 방향). 넓적한 붓으로 짧게 그은 것은 모양의 긴 쪽이 결과 다르다.
    #   결이 뚜렷하지 않으면(얼룩, 소용돌이) 모양의 긴 쪽을 보고, 그것도 뚜렷하지 않으면 돌리지 않는다.
    sm = ndimage.gaussian_filter(cov, 1.5)
    gy, gx = np.gradient(sm)
    jxx, jxy, jyy = float((gx * gx).sum()), float((gx * gy).sum()), float((gy * gy).sum())
    val, vec = np.linalg.eigh(np.array([[jxx, jxy], [jxy, jyy]]))
    if (val[1] - val[0]) / max(val[1] + val[0], 1e-9) > 0.15:
        axis = vec[:, 0]                                                  # 변화가 가장 작은 방향
    else:
        ys, xs = np.nonzero(cov > 0.1)
        pts = np.stack([xs, ys], axis=1).astype(np.float64)
        val, vec = np.linalg.eigh(np.cov((pts - pts.mean(axis=0)).T, aweights=cov[ys, xs]))
        if np.sqrt(val[1] / max(val[0], 1e-9)) < min_ratio:
            return cov, 0.0
        axis = vec[:, 1]
    ang = float(np.degrees(np.arctan2(axis[1], axis[0])))
    ang = ang - 180 if ang > 90 else ang + 180 if ang < -90 else ang      # 덜 돌리는 쪽으로
    return ndimage.rotate(cov, ang, reshape=True, order=1, mode="constant", cval=0.0), ang


def pack(zip_path):
    import io
    import zipfile
    z = zipfile.ZipFile(zip_path)
    os.makedirs(os.path.join(OUT, "splatters"), exist_ok=True)
    groups, lines = {"": [], "splatters": []}, []
    for n in range(103):
        if n in PACK_DROPPED:
            continue
        im = Image.open(io.BytesIO(z.read("grunge_brushes/normal_opacity/brush%03d.png" % n))).convert("RGBA")
        a = np.asarray(im.getchannel("A"), dtype=np.float32) / 255.0
        cov = np.clip(a / max(np.percentile(a[a > 0.1], 92), 1e-3), 0, 1)       # 가장 짙은 곳을 흰색으로
        sub = "" if n in PACK_STROKES else "splatters"
        cov, ang = lie_flat(cov, 1.25 if sub == "" else 1.6)
        rows, cols = np.nonzero(cov > 0.04)
        cov = cov[rows.min():rows.max() + 1, cols.min():cols.max() + 1]
        name = "grunge_%03d.png" % n
        s = save_tile(cov, os.path.join(OUT, sub, name))
        groups[sub].append(os.path.join(OUT, sub, name))
        lines.append("| `%s` | `brush%03d.png` | %s | %d × %d | %.2f | %s |" % ((sub + "/" if sub else "") + name, n, "붓 자국" if sub == "" else "얼룩·번짐",
                                                                              im.width, im.height, s, "%.0f°" % ang if ang else "—"))
        print(name, sub or "(붓 자국)", im.size, "배율 %.2f" % s)
    overview(groups[""], os.path.join(OUT, "_overview_grunge.png"), cols=5)
    overview(groups["splatters"], os.path.join(OUT, "splatters", "_overview.png"), cols=6)
    text = LIST_PACK.format(strokes=len(groups[""]), splats=len(groups["splatters"]), table="\n".join(lines), page=PACK_PAGE)
    open(os.path.join(OUT, "list_grunge.md"), "w", encoding="utf-8", newline="\n").write(text)


LIST_PAINT = """# stroke_* — 그림에서 잘라 낸 붓 자국 ({count}개)

화가 {artist}가 위키미디어 공용에 {license}(퍼블릭 도메인 기증)로 올린 구아슈·수채 그림 7장에서 잘랐다.

- **가공:** 붓 자국을 가로로 눕히고, 종이색에서 붓 자국 색으로 얼마나 갔는지를 값으로 바꿨다. 색이 다른 옆 붓 자국은 걸러 냈다.
  다른 붓 자국과 이어져 끝이 없는 쪽은 붓이 들린 것처럼 다듬었다 (표의 "끝"). 그 끝은 그림 그대로가 아니다.
- **다시 만들기:** `python tools/make_brush_strokes.py paint <받아 둔 그림 폴더>`

| 파일 | 그림 | 자리 | 원본에서의 크기 (픽셀) | 배율 | 끝 |
|---|---|---|---|---|---|
{table}

"원본에서의 크기"는 1920픽셀 판에서 잰 것이고, "배율"은 그것을 타일에 맞추느라 곱한 값이다. 배율이 1보다 큰 것은 원본보다 키운 것이라 조금 흐리다.

## 출처

작가: {artist}. 라이선스: {license} — 2026-12-14에 위키미디어 공용의 파일 정보에서 확인.

{sources}
"""

LIST_PACK = """# grunge_* — 붓 자국 묶음에서 온 것 (붓 자국 {strokes}개, 얼룩·번짐 {splats}개)

OpenGameArt의 "100 grunge brushstrokes and splatters set" (`grunge_brushes.zip`, 103장)을 바꾼 것이다. 수채 붓 자국과 얼룩을 스캔한 그림이다.

- **출처:** {page}
- **라이선스:** 그 페이지의 표기를 따른다. 검색 결과에는 CC0로 나온다. 페이지가 자동 접근을 막아 이 목록을 만든 쪽(Claude)은 페이지를 직접 읽지 못했고, 압축 파일 안에는 라이선스 글이 없다. **배포 전에 페이지에서 한 번 확인할 것.**
- **가공:** 묶음의 `normal_opacity` 판(물감의 짙고 옅음이 남아 있다)의 알파를 값으로 썼다. 가장 짙은 곳이 흰색이 되게 밝기를 맞추고, 길쭉한 것은 가로로 눕혔다 (표의 "돌린 각도").
- **갈래:** 붓 자국은 이 폴더에, 얼룩·번짐·튄 자국은 `splatters/`에 두었다. 눈으로 보고 가른 것이라, 옮기고 싶은 것은 옮기면 된다.
- **뺀 것:** 사용자가 후보에서 뺀 것(스크립트의 `PACK_DROPPED`)은 이 목록에 없다.
- **다시 만들기:** `python tools/make_brush_strokes.py pack <grunge_brushes.zip>`

| 파일 | 묶음 안의 이름 | 갈래 | 원본 크기 (픽셀) | 배율 | 돌린 각도 |
|---|---|---|---|---|---|
{table}

"배율"은 원본을 타일에 맞추느라 곱한 값이다. 1보다 큰 것은 원본보다 키운 것이라 조금 흐리다.
"""

OUT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Assets", "Textures", "BrushStrokes"))

if len(sys.argv) == 3 and sys.argv[1] in ("paint", "pack"):
    os.makedirs(OUT, exist_ok=True)
    (paint if sys.argv[1] == "paint" else pack)(sys.argv[2])
    print("saved", OUT)
else:
    sys.exit("python tools/make_brush_strokes.py paint <받아 둔 그림 폴더>  |  pack <grunge_brushes.zip>")
