# 붓 자국 텍스처 후보

셰이더의 붓 면(붓 자국 칸)에 쓸 붓 자국 그림의 **후보**다. 엔진은 아직 이 폴더를 읽지 않는다.

- **고르는 법:** 별로인 `stroke_*.png`를 지운다. 남은 파일이 곧 목록이다. `_overview.png`는 한눈에 보는 묶음 그림이고 지워도 된다.
- **형식:** 512 × 256, 8비트 흑백. 값 = 물감이 덮은 정도 (흰색 = 물감, 검정 = 빈 곳). 붓 자국은 가로로 누워 있고 타일 가운데에 있다. 색은 없다.
- **모두 실제 붓 자국이다.** 화가 Fons Heijnsbroek가 위키미디어 공용에 CC0 1.0(퍼블릭 도메인 기증)로 올린 구아슈·수채 그림 7장에서 잘랐다. 표시 의무는 없지만 출처를 남긴다.
- **가공:** 붓 자국을 가로로 눕히고, 종이색에서 붓 자국 색으로 얼마나 갔는지를 값으로 바꿨다. 색이 다른 옆 붓 자국은 걸러 냈다.
  다른 붓 자국과 이어져 끝이 없는 쪽은 붓이 들린 것처럼 다듬었다 (아래 표의 "끝"). 그 끝은 그림 그대로가 아니다.
- **다시 만들기:** `python tools/make_brush_strokes.py <받아 둔 그림 폴더>`. 지운 파일도 다시 생기므로, 추린 뒤에는 스크립트의 `STROKES`에서도 그 줄을 뺀다.

## 목록 (19개)

| 파일 | 그림 | 자리 | 원본에서의 크기 (픽셀) | 배율 | 끝 |
|---|---|---|---|---|---|
| `stroke_01.png` | Locking Sign (2004) | 파랑 위 | 652 × 140 | 0.74 | 양쪽 다 그림 그대로 |
| `stroke_02.png` | Locking Sign (2004) | 파랑 아래 | 540 × 115 | 0.89 | 양쪽 다 그림 그대로 |
| `stroke_03.png` | Locking Sign (2004) | 적갈색 | 1193 × 247 | 0.40 | 한쪽 끝을 다듬음 |
| `stroke_04.png` | Locking Sign (2004) | 빨강 | 1020 × 263 | 0.47 | 한쪽 끝을 다듬음 |
| `stroke_05.png` | Locking Sign (2004) | 짙은 초록 왼쪽 | 638 × 122 | 0.75 | 한쪽 끝을 다듬음 |
| `stroke_06.png` | Locking Sign (2004) | 짙은 초록 아래 | 564 × 109 | 0.85 | 한쪽 끝을 다듬음 |
| `stroke_07.png` | Togetherly 3. (2003) | 초록 가로 | 296 × 108 | 1.62 | 양쪽 끝을 다듬음 |
| `stroke_08.png` | Basic Quin (2004) | 검정 비스듬 | 893 × 196 | 0.54 | 한쪽 끝을 다듬음 |
| `stroke_09.png` | Basic Quin (2004) | 검정 세로 | 1129 × 208 | 0.43 | 양쪽 다 그림 그대로 |
| `stroke_10.png` | Basic Quin (2004) | 노랑 마른 붓 | 397 × 158 | 1.21 | 한쪽 끝을 다듬음 |
| `stroke_11.png` | Basic Quin (2004) | 파랑 고리 옆 | 763 × 165 | 0.63 | 양쪽 끝을 다듬음 |
| `stroke_12.png` | Kitgen 8. (2008) | 검정 위 | 578 × 181 | 0.83 | 한쪽 끝을 다듬음 |
| `stroke_13.png` | Kitgen 8. (2008) | 검정 아래 | 711 × 211 | 0.68 | 한쪽 끝을 다듬음 |
| `stroke_14.png` | Kitgen 8. (2008) | 분홍 | 593 × 263 | 0.81 | 한쪽 끝을 다듬음 |
| `stroke_15.png` | Color Signs 7. (2004) | 검정 가는 선 | 680 × 77 | 0.71 | 양쪽 끝을 다듬음 |
| `stroke_16.png` | Color Signs 7. (2004) | 검정 꼬리 | 399 × 79 | 1.20 | 한쪽 끝을 다듬음 |
| `stroke_17.png` | Signs 1. (2004) | 파랑 왼쪽 | 686 × 109 | 0.70 | 한쪽 끝을 다듬음 |
| `stroke_18.png` | Signs 2. (2004) | 노랑 가는 선 | 487 × 74 | 0.99 | 양쪽 끝을 다듬음 |
| `stroke_19.png` | Signs 2. (2004) | 검정 쓸기 | 772 × 152 | 0.62 | 한쪽 끝을 다듬음 |

"원본에서의 크기"는 1920픽셀 판에서 잰 것이고, "배율"은 그것을 타일에 맞추느라 곱한 값이다. 배율이 1보다 큰 것은 원본보다 키운 것이라 조금 흐리다.

## 출처

작가: Fons Heijnsbroek. 라이선스: CC0 1.0 — 2026-12-14에 위키미디어 공용의 파일 정보에서 확인.

- **Basic Quin (2004)** — https://commons.wikimedia.org/wiki/File:%27Basic_Quin%27_-_abstract_gouache_painting_on_paper_with_turning_brush_strokes_and_paint_texture,_created_by_Dutch_artist_Fons_Heijnsbroek_in_2004.png
- **Color Signs 7. (2004)** — https://commons.wikimedia.org/wiki/File:%27Color_Signs_7.%27_-_abstract_gouache_painting_on_paper_with_brushstrokes_and_paint_texture,_created_by_Dutch_artist_Fons_Heijnsbroek_in_2004.png
- **Locking Sign (2004)** — https://commons.wikimedia.org/wiki/File:%27Locking_Sign%27_-_abstract_gouache_painting_on_paper_with_brush_strokes_%26_paint_textures,_by_Dutch_artist_Fons_Heijnsbroek_in_2004.png
- **Signs 1. (2004)** — https://commons.wikimedia.org/wiki/File:%27Signs_1.%27_-_abstract_gouache_painting_on_paper_with_brushstrokes_and_paint_texture,_created_by_Dutch_artist_Fons_Heijnsbroek_in_2004.png
- **Signs 2. (2004)** — https://commons.wikimedia.org/wiki/File:%27Signs_2.%27_-_abstract_gouache_painting_on_paper_with_brush_strokes_and_paint_texture,_created_by_Dutch_artist_Fons_Heijnsbroek_in_2004.png
- **Togetherly 3. (2003)** — https://commons.wikimedia.org/wiki/File:%27Togetherly_3.%27_-_abstract_gouache_painting_on_paper_in_color_shapes_with_brush_strokes_and_paint_texture,_created_by_Dutch_artist_Fons_Heijnsbroek_in_2003.png
- **Kitgen 8. (2008)** — https://commons.wikimedia.org/wiki/File:Kitgen_8.%27_-_small_abstract_watercolor_painting_with_brush_stroke_textures_%26_layers,_painted_by_Dutch_artist_Fons_Heijnsbroek_in_2008_-_abstract_gouache._Free_art_image_in_high_TIFF_resolution.tif
