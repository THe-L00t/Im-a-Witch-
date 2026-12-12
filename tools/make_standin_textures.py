# make_standin_textures.py — 대용(코드로 만든) 식물의 잎 아틀라스를 만든다.
#   python tools/make_standin_textures.py   →  Assets/Textures/standin_leaves.png (1024x1024, 4x4 타일)
#
# 모델링 규칙 3.1: 잎맥·가장자리 색은 아틀라스 타일에 그리고, 잎의 UV는 그 타일을 가리킨다.
# 실제 식물 에셋이 오기 전까지, 예전에 셰이더가 UV로 그리던 잎맥(주맥 + 측맥)을 같은 식으로 텍스처에 옮겨 둔 것이다.
# 타일 안 좌표: u = 잎 폭 방향 (0.5 = 주맥), v = 잎밑 0 → 잎끝 1.  타일 번호는 Game/StandInMeshes.h 의 LeafTile 과 같다.
# 값은 "곱하는 색"이다: 잎몸 = BODY, 잎맥 = 흰색(더 밝고 덜 진함), 가장자리 = 조금 어둡게.
# 재질 기본색을 타일 평균의 역수로 두므로(Game/WorldGen.cpp) 멀리서 본 식물 색은 텍스처를 쓰기 전과 같다.
import os
import numpy as np
from PIL import Image

TILE, GRID, SS = 256, 4, 4                    # 타일 한 변, 한 줄 타일 수, 다듬기용 확대 배율
BODY = np.array([0.72, 0.84, 0.60])           # 잎몸 (선형). 잎맥(1,1,1)과의 비 = 예전 셰이더 잎맥의 밝기·채도 변화와 비슷하게 잡았다
TILES = {0: None, 1: 0, 2: 5, 3: 7, 4: 6}     # 타일 번호 → 측맥 쌍 수 (None = 무늬 없음: 줄기, 0 = 주맥만: 풀잎)

def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)

def tile(count):
    n = TILE * SS
    v, u = np.meshgrid((np.arange(n) + 0.5) / n, (np.arange(n) + 0.5) / n, indexing="ij")
    if count is None:
        mult = np.ones((n, n, 1)) * BODY
    else:
        uu = np.abs(u * 2 - 1)                               # 0 = 주맥, 1 = 가장자리
        vein = 1 - smoothstep(0.04, 0.07, uu)
        if count > 0:
            s = v * count - uu * 1.1                         # 측맥은 바깥으로 갈수록 잎끝 쪽으로 기운다
            sec = (1 - smoothstep(0.07, 0.10, np.abs(s - np.floor(s) - 0.5))) * (1 - uu)
            vein = np.maximum(vein, sec * 0.6)
        edge = 1 - 0.06 * smoothstep(0.75, 1.0, uu)          # 가장자리는 살짝 진하게
        vein = vein[..., None]
        mult = (BODY * (1 - vein) + 1.0 * vein) * edge[..., None]
    return mult.reshape(TILE, SS, TILE, SS, 3).mean(axis=(1, 3))   # 선형 공간에서 줄인다

def to_srgb(x):
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * np.power(np.maximum(x, 1e-9), 1 / 2.4) - 0.055)

atlas = np.ones((TILE * GRID, TILE * GRID, 3)) * BODY
for index, count in TILES.items():
    r, c = divmod(index, GRID)
    atlas[r * TILE:(r + 1) * TILE, c * TILE:(c + 1) * TILE] = tile(count)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Assets", "Textures", "standin_leaves.png")
Image.fromarray((to_srgb(atlas) * 255 + 0.5).astype(np.uint8), "RGB").save(out)
print("saved", os.path.normpath(out), atlas.shape)
