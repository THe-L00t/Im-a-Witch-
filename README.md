# Im-a-Witch-

## 빌드

- Visual Studio 2026 (도구 집합 v145), C++20, DirectX 12, x64.
- `Im-a-Witch.slnx`를 VS에서 열거나, `build.cmd [Debug|Release]`로 빌드한다.
- 결과: `bin\<구성>\Witch.exe`. 셰이더는 빌드 때 실행 파일 옆 `Shaders\`로 복사된다.

## 구조

| 폴더 | 내용 |
|---|---|
| `Engine/Core` | 창, 입력, 타이머, 메인 루프(`Application`), 공통 도우미 |
| `Engine/Graphics` | D3D12 장치·스왑체인·프레임 동기화(`GraphicsDevice`), 셰이더·파이프라인, 메시, 궤도 카메라 |
| `Game` | 게임 실행 파일 (`WitchApp`) |
| `Shaders` | HLSL |

## 실행 옵션

| 옵션 | 뜻 |
|---|---|
| `--capture <파일.bmp>` | 지정 프레임 화면을 BMP로 저장하고 종료 |
| `--capture-frame <N>` | 캡처할 프레임 (기본 30) |
| `--frames <N>` | N 프레임 뒤 종료 |
| `--debug-layer` | 릴리스에서도 D3D12 디버그 레이어 켬 (디버그 빌드는 기본) |
| `--no-vsync` | 수직 동기 끔 |

실행 로그는 실행 파일 옆 `witch_log.txt`에 남는다. 디버그 레이어가 켜져 있으면 D3D12 경고·오류도 여기에 적힌다.

조작(시험 장면): 오른쪽 드래그 = 카메라 회전, Q/E = 45도 돌리기, 휠 = 확대·축소, Esc = 종료.