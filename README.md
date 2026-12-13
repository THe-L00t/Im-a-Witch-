# Im-a-Witch-

디오라마 큐브로 내려다보는 마법 식물 채집 게임 「I'm a Witch」. 자체 DirectX 12 엔진으로 만든다.
기획은 `기획/기획안.md`, 엔진과 그래픽 문서는 `기술/`에 있다.

## 기준

| 항목 | 값 |
|---|---|
| 해상도 | FHD (1920×1080) |
| 그래픽카드 | RTX 20 계열 이상 (DXR 1.1 인라인 레이 트레이싱) |
| 목표 프레임 | 60. 프레임 시간이 넘치면 품질 단계를 스스로 낮춘다 (`기술/프레임워크_보고서.md` §6) |
| 그래픽 기준 | 롤 드라마 「아케인」의 칠 방식 + `기획/팔레트.png` (`기술/아케인풍_렌더링_조사.md`) |

## 빌드

- Visual Studio 2026 (도구 집합 v145), C++20, DirectX 12, x64. 외부 라이브러리 없음 (Windows SDK만).
- `Im-a-Witch.slnx`를 VS에서 열거나 `build.cmd [Debug|Release]`.
- 결과: `bin\<구성>\Witch.exe`. 셰이더(HLSL, 셰이더 모델 6.6)는 빌드 때 DXC로 컴파일되어 `bin\<구성>\Shaders\`에 놓인다.
- 셰이더만 고쳤을 때: `tools\compile_shaders.cmd bin\Release\Shaders Release`.
- 에셋은 `Assets\`에서 읽는다. 실행 파일 옆에 없으면 위 폴더들에서 찾는다 (개발 중에는 저장소 루트의 `Assets\`).

## 구조

| 폴더 | 내용 |
|---|---|
| `Engine/Core` | 창, 입력, 타이머, 메인 루프(`Application`), 명령줄, 로그 |
| `Engine/RHI` | D3D12 장치 계층(`Device`): 바인드리스 서술자 힙, 프레임 업로드 영역, 비차단 업로드, 지연 해제, 화면 캡처 |
| `Engine/Render` | 지연 렌더러(`Renderer`), 메시 풀, 텍스처, 인스턴스 격자, 레이 트레이싱 장면, 지형(물·용암), 바람, 디오라마 큐브·카메라, 숲의 빛 기둥 |
| `Engine/Anim` | 뼈대 애니메이션 (뼈대, 클립, 교차 페이드) |
| `Game` | 실행 파일. 앱 껍데기(`WitchGame`), 씬(`Scenes/`), 게임 시계(밤낮), 시험 세계와 대용 모델 |
| `Shaders` | HLSL. `Shared.hlsli`는 C++과 함께 쓰는 GPU 데이터 형식 |
| `Assets` | 텍스처 등 에셋 파일 |
| `tools` | 셰이더 컴파일, 캡처 세트, 대용 텍스처 만들기 |
| `기획`, `기술` | 문서와 목업 |

## 씬

타이틀 → 커스터마이징 → "우리 마을은 어디에...?"(시작 지형 정하기) → 인게임.
지금 내용이 있는 것은 인게임뿐이라 기본 시작 씬도 인게임이다. 나머지 셋은 클래스 구성만 있다.

## 조작 (인게임)

| 키 | 동작 |
|---|---|
| W A S D, Shift | 걷기, 달리기 |
| Q / E | 카메라 45° 돌리기 |
| 휠, R / F | 확대·축소, 기울기 |
| G, C | 채집 동작, 대화 동작 |
| T, `[` / `]` | 시간 빠르게(60배), 한 시간 뒤로 / 앞으로 |
| F1 ~ F4 | 씬 바로 가기 (타이틀, 커스터마이징, 우리 마을은 어디에...?, 인게임) |
| Esc | 끝내기 |

## 실행 인자

| 인자 | 뜻 |
|---|---|
| `--capture <파일.bmp>`, `--capture-frame <N>` | 그 프레임의 화면을 저장하고 끝낸다 (기본 30번째 프레임) |
| `--frames <N>`, `--no-vsync` | N프레임 뒤 끝낸다 / 수직 동기 끔 (프레임 시간을 잴 때) |
| `--debug-layer` | 릴리스에서도 D3D12 디버그 레이어를 켠다 |
| `--scene title\|customize\|world\|ingame`, `--scene-tour <N>` | 시작 씬 / N프레임마다 다음 씬으로 |
| `--time <시>`, `--time-speed <배>` | 시작 시각, 시간 흐름 배율 |
| `--pos x,z`, `--walk-to x,z`, `--anim <이름>`, `--anim-time <초>` | 주인공 위치, 그 자리까지 걷기, 동작 고정 |
| `--pitch`, `--distance`, `--fov`, `--yaw-step`, `--yaw-deg`, `--look x,z`, `--target-height`, `--lock-cube x,z` | 카메라와 큐브 |
| `--no-rt`, `--ao-rays <N>`, `--quality <N>`, `--target-fps <N>` | 레이 트레이싱 끔, AO 레이 수, 품질 단계 고정, 목표 프레임 (0 = 자동 조절 끔) |
| `--style painterly`, `--stroke`, `--edge-light`, `--hand-line`, `--sky-paint`, `--stars`, `--no-crease` | 아케인풍 칠의 항목별 세기 (0 = 끔) |
| `--wind <세기>`, `--wind-dir <도>` | 바람 세기 (0 = 없음, 1 = 기본), 불어 가는 방향 |
| `--freeze-time <초>`, `--fixed-dt <초>`, `--capture-count <N>` | 바람·물의 시간을 멈춤 / 프레임 시간을 고정 / `--capture-frame`부터 N장을 이어 찍기 (움직임 확인) |
| `--debug-view <N>` | 확인용 화면 (6 명암 단계, 7 환경광, 8 주변 색, 9 붓결, 10 선 마스크, 11 선 끔, 13 잎을 비쳐 드는 빛) |

시험용 용암 자리를 보려면: `--pos 29,-23.5 --lock-cube 31.5,-20.5`. 시험 숲: `--pos -30,22`.

실행 로그는 실행 파일 옆 `witch_log.txt`에 남는다.
