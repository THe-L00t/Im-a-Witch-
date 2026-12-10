# 셰이딩 목업 s1 후처리: 보정(블룸·분할톤·비네트) + 전체 시트 + 이전(모델링 목업 v3) 대비 비교 시트
# 사용: python post_s1.py <s1 렌더 폴더> <v3 렌더 폴더(_보정 png 있는 곳)>
import sys, os, numpy as np
from PIL import Image, ImageFilter, ImageDraw, ImageFont
D = sys.argv[1]; V3 = sys.argv[2]
names = ['s1_hero_045', 's1_000', 's1_315', 's1_270', 's1_closeup', 's1_macro_길가', 's1_macro_개울가', 's1_macro_초지', 's1_macro_참나무', 's1_macro_단면']
def grade(fn):
    a = np.asarray(Image.open(os.path.join(D, fn + '.png')).convert('RGB')).astype(float) / 255
    lum = a.mean(2, keepdims=True)
    hi = np.clip((a - 0.82) / 0.18, 0, 1) * a
    bl = np.asarray(Image.fromarray((hi * 255).astype('uint8')).filter(ImageFilter.GaussianBlur(22))).astype(float) / 255
    a = a + bl * 0.3
    a = a * (1 - lum) * np.array([0.97, 0.95, 1.05]) + a * lum * np.array([1.05, 1.01, 0.93])
    a = 0.03 + a * 0.98
    h, w = a.shape[:2]; y, x = np.mgrid[0:h, 0:w]; r = np.sqrt(((x - w / 2) / (w / 2)) ** 2 + ((y - h / 2) / (h / 2)) ** 2)
    a = a * (1 - 0.14 * np.clip(r - 0.55, 0, 1)[..., None])
    out = Image.fromarray((np.clip(a, 0, 1) * 255).astype('uint8')); out.save(os.path.join(D, fn + '_보정.png')); return out
G = {n: grade(n) for n in names}
F = 'C:/Windows/Fonts/'; T = ImageFont.truetype(F + 'malgunbd.ttf', 34); L = ImageFont.truetype(F + 'malgunbd.ttf', 22); S = ImageFont.truetype(F + 'malgun.ttf', 17)
BG = (240, 228, 214); INK = (48, 41, 45); SUB = (120, 100, 95)

# ---- 전체 시트
pad = 24; big = (1200, 675); sm = (570, 321)
W = pad * 3 + big[0] + sm[0]
im = Image.new('RGB', (W, 140 + 34 + big[1] + 3 * (pad + 34 + sm[1]) + pad), BG); d = ImageDraw.Draw(im)
d.text((pad, 24), '셰이딩 목업 s1 — 모델은 v3 그대로, 셰이딩만 애니풍', font=T, fill=INK)
d.text((pad + 2, 72), '① 명암 2단(경계 칼선, 면 안 평탄) ② 재질별 그늘색(청록·적갈보라·남보라, 채도↑, 제 색 유지 바닥값) ③ 풀·낙엽 법선 위쪽, 참나무 잎 법선 잎덩이 방향 85%', font=S, fill=SUB)
d.text((pad + 2, 98), '④ AO는 맞닿는 곳 좁은 띠만 ⑤ 빛 쪽 가장자리 림라이트 ⑥ 집·소품·마녀만 외곽선(기본색을 어둡게) ⑦ 질감 3단 색면 · 물/머리 하이라이트 · 태양 0.4°(또렷한 그림자)', font=S, fill=SUB)
def put(img, n, lab, x, y, size):
    dd = ImageDraw.Draw(img); dd.text((x, y), lab, font=L, fill=INK); img.paste(G[n].resize(size, Image.LANCZOS), (x, y + 34))
y0 = 140; x1 = pad * 2 + big[0]
put(im, 's1_hero_045', '메인 — 45°', pad, y0, big); put(im, 's1_closeup', '클로즈업', x1, y0, sm); put(im, 's1_000', '0°', x1, y0 + 34 + sm[1] + 12, sm)
cols = [pad, pad * 2 + sm[0], pad * 3 + 2 * sm[0]]
rows = [[('s1_315', '315°'), ('s1_270', '270°'), ('s1_macro_단면', '큐브 단면')],
        [('s1_macro_길가', '길가'), ('s1_macro_초지', '초지'), ('s1_macro_개울가', '개울가')],
        [('s1_macro_참나무', '참나무')]]
y = y0 + 34 + big[1] + pad
for r in rows:
    for c, (n, lab) in zip(cols, r): put(im, n, lab, c, y, sm)
    y += 34 + sm[1] + pad
im.save(os.path.join(D, '셰이딩목업_s1.png')); print('sheet', im.size)

# ---- 비교 시트: 왼쪽 이전(모델링 목업 v3) / 오른쪽 셰이딩 s1
pairs = [('hero_045', '메인 45°'), ('macro_길가', '길가'), ('macro_초지', '초지'), ('macro_참나무', '참나무'), ('closeup', '클로즈업')]
cw = (880, 495); W2 = pad * 3 + cw[0] * 2
im2 = Image.new('RGB', (W2, 120 + len(pairs) * (34 + cw[1] + pad)), BG); d2 = ImageDraw.Draw(im2)
d2.text((pad, 24), '셰이딩 비교 — 왼쪽: 이전(모델링 목업 v3)  /  오른쪽: 셰이딩 s1', font=T, fill=INK)
d2.text((pad + 2, 74), '같은 모델 · 같은 카메라 · 같은 후보정. 바뀐 것은 셰이더·조명(태양 크기)·외곽선·질감 단계뿐', font=S, fill=SUB)
y = 120
for k, lab in pairs:
    a = Image.open(os.path.join(V3, f'v3_{k}_보정.png')).convert('RGB').resize(cw, Image.LANCZOS)
    b = G[f's1_{k}'].resize(cw, Image.LANCZOS)
    d2.text((pad, y), lab + ' — 이전', font=L, fill=SUB); d2.text((pad * 2 + cw[0], y), lab + ' — s1', font=L, fill=INK)
    im2.paste(a, (pad, y + 34)); im2.paste(b, (pad * 2 + cw[0], y + 34)); y += 34 + cw[1] + pad
im2.save(os.path.join(D, '셰이딩비교_v3_s1.png')); print('compare', im2.size)
