import sys, os, numpy as np
from PIL import Image, ImageFilter, ImageDraw, ImageFont
D = sys.argv[1]
names = ['v3_hero_045', 'v3_000', 'v3_315', 'v3_270', 'v3_closeup', 'v3_macro_길가', 'v3_macro_개울가', 'v3_macro_초지', 'v3_macro_참나무', 'v3_macro_단면']
def grade(fn):
    a = np.asarray(Image.open(os.path.join(D, fn + '.png')).convert('RGB')).astype(float) / 255
    lum = a.mean(2, keepdims=True)
    hi = np.clip((a - 0.82) / 0.18, 0, 1) * a
    bl = np.asarray(Image.fromarray((hi * 255).astype('uint8')).filter(ImageFilter.GaussianBlur(22))).astype(float) / 255
    a = a + bl * 0.3
    a = a * (1 - lum) * np.array([0.97, 0.95, 1.05]) + a * lum * np.array([1.05, 1.01, 0.93])
    a = 0.04 + a * 0.97
    h, w = a.shape[:2]; y, x = np.mgrid[0:h, 0:w]; r = np.sqrt(((x - w / 2) / (w / 2)) ** 2 + ((y - h / 2) / (h / 2)) ** 2)
    a = a * (1 - 0.16 * np.clip(r - 0.55, 0, 1)[..., None])
    out = Image.fromarray((np.clip(a, 0, 1) * 255).astype('uint8')); out.save(os.path.join(D, fn + '_보정.png')); return out
G = {n: grade(n) for n in names}
F = 'C:/Windows/Fonts/'; T = ImageFont.truetype(F + 'malgunbd.ttf', 34); L = ImageFont.truetype(F + 'malgunbd.ttf', 22); S = ImageFont.truetype(F + 'malgun.ttf', 17)
BG = (240, 228, 214); INK = (48, 41, 45); SUB = (120, 100, 95)
pad = 24; big = (1200, 675); sm = (570, 321)
W = pad * 3 + big[0] + sm[0]
im = Image.new('RGB', (W, 140 + 34 + big[1] + 3 * (pad + 34 + sm[1]) + pad), BG); d = ImageDraw.Draw(im)
d.text((pad, 24), '디오라마 큐브 목업 v3 — 형태 사실 · 색감 애니풍 · 높이 지형', font=T, fill=INK)
d.text((pad + 2, 72), '유럽참나무(결각 잎·가지끝 잎모임·낮게 갈라지는 굵은 주지) · 초지 벼과 3종+이삭 · 골풀 · 데이지 · 해어벨 · 토끼풀 · 미나리아재비', font=S, fill=SUB)
d.text((pad + 2, 98), '배치: 길가(밟힘)=짧은 풀·데이지·토끼풀 / 초지=긴 풀·이삭·해어벨(건조)·미나리아재비(습윤) / 참나무 그늘=성긴 풀·낙엽 / 개울가=골풀 · 지형: 언덕 +1.15m, 개울 바닥 -0.68m', font=S, fill=SUB)
def put(n, lab, x, y, size):
    d.text((x, y), lab, font=L, fill=INK); im.paste(G[n].resize(size, Image.LANCZOS), (x, y + 34))
y0 = 140; x1 = pad * 2 + big[0]
put('v3_hero_045', '메인 — 45°', pad, y0, big); put('v3_closeup', '클로즈업', x1, y0, sm); put('v3_000', '0°', x1, y0 + 34 + sm[1] + 12, sm)
cols = [pad, pad * 2 + sm[0], pad * 3 + 2 * sm[0]]
rows = [[('v3_315', '315°'), ('v3_270', '270°'), ('v3_macro_단면', '큐브 단면 — 잘린 가지 나이테')],
        [('v3_macro_길가', '길가 — 데이지·토끼풀·짧은 풀'), ('v3_macro_초지', '초지 — 해어벨·미나리아재비·이삭'), ('v3_macro_개울가', '개울가 — 습한 둑·골풀')],
        [('v3_macro_참나무', '참나무 — 수형·잎')]]
y = y0 + 34 + big[1] + pad
for r in rows:
    for c, (n, lab) in zip(cols, r): put(n, lab, c, y, sm)
    y += 34 + sm[1] + pad
im.save(os.path.join(D, '시점목업_v3.png')); print('sheet', im.size)
