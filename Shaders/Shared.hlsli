// Shared.hlsli — C++과 HLSL이 함께 쓰는 GPU 데이터 형식. 한쪽만 고치지 말 것.
// 규칙: float3 뒤에는 반드시 스칼라 하나를 붙여 16바이트 경계를 맞춘다 (cbuffer 패킹).
#ifndef WITCH_SHARED_HLSLI
#define WITCH_SHARED_HLSLI

#ifdef __cplusplus
#include <DirectXMath.h>
#include <cstdint>
namespace witch::gpu
{
    using float2 = DirectX::XMFLOAT2;
    using float3 = DirectX::XMFLOAT3;
    using float4 = DirectX::XMFLOAT4;
    using float4x4 = DirectX::XMFLOAT4X4;
    using uint = uint32_t;
#define ROW_MAJOR
#else
#define ROW_MAJOR row_major
#endif

// 재질 플래그
#define MATERIAL_SOLID    0x1   // 닫힌 고체: 큐브에 잘리면 단면을 채운다
#define MATERIAL_OUTLINE  0x2   // 외곽선 (집·소품·인물만)
#define MATERIAL_THIN     0x4   // 잎·풀·꽃잎: 양면, 큐브 밖은 그냥 버림
#define MATERIAL_EMISSIVE 0x8   // 스스로 빛남 (창 불빛) — 명암 없음

// 재질 질감 방식 (GpuMaterial.texMode)
#define TEX_FLAT     0          // 기본색만
#define TEX_NOISE3   1          // 불규칙 색면 (나무·돌·벽): 두 색이 부드러운 3단 얼룩으로 섞이고, 셋째 색이 드문드문 얹힌다
#define TEX_NOISE    2          // 노이즈 부드러운 섞임 (물)

// G버퍼 픽셀 종류 (gMaterial 비트 16~17). 비트 18~31 = 물체 번호 (외곽선 패스가 이웃 물체를 구분한다)
#define PIXEL_LIT      0        // 툰 명암
#define PIXEL_SECTION  1        // 큐브에 잘린 고체 단면 (위치 = 시선이 큐브에 들어온 점)
#define PIXEL_UNLIT    2        // 발광: 기본색 그대로

// 그리기 플래그 (DrawConstants.flags, 재질 플래그와 함께 씀)
#define DRAW_SKINNED      0x100 // 뼈대 변형 (bonesByteOffset에 3x4 행렬들)
#define DRAW_SWAY         0x200 // 바람에 기울인 풀·꽃: 인스턴스 행렬에 전단이 들어 있다 → 법선은 역전치로 옮긴다
#define DRAW_REST_ORIGIN  0x400 // 바람에 도는 가지 묶음: 무늬 어긋남을 서 있는 자세의 원점으로 만든다 (originByteOffset에 인스턴스마다 float4)

// 그림자 맵 크기
#define SHADOW_MAP_SIZE 4096

// 레이 트레이싱 장면(TLAS)의 InstanceID = 재질 번호. 지형은 이 값 (맞은 자리의 지면 색 지도를 읽는다).
#define RT_TERRAIN_ID 0xFFFFFF
// 레이 트레이싱 장면의 인스턴스 마스크: 식물(얇은 재질)과 그 밖을 가른다 — 풀잎끼리의 그림자와 물체가 드리운 그림자를 따로 세려고.
#define RT_MASK_SOLID 0x01      // 집·소품·인물·줄기·지형
#define RT_MASK_PLANT 0x02      // 잎·풀·꽃잎 (MATERIAL_THIN)

struct FrameConstants
{
    ROW_MAJOR float4x4 viewProj;
    ROW_MAJOR float4x4 invViewProj;
    ROW_MAJOR float4x4 lightViewProj;

    float3 cameraPos;      float time;
    float3 sunDir;         float sunIntensity;   // sunDir = 빛이 나아가는 방향. 빛값(명암 단계를 고르는 값) = intensity × ndl + ambient × AO
    float3 litColor;       float ambient;        // litColor = 해(밤에는 달) 색. ambient = 빛값에 들어가는 환경광 양
    float3 shadeColor;     float dayFactor;      // shadeColor = 환경광에 곱하는 색 (낮 1, 밤·숲 = 어둡고 푸름)
    float3 cubeMin;        float sectionDepth;   // 디오라마 큐브 (윗면은 열림: cubeMax.y는 쓰지 않음)
    float3 cubeMax;        float shadowNormalBias;
    float3 skyTop;         float shadowTexel;    // 하늘 그라데이션 (화면 위 → 아래)
    float3 skyMid;         uint  frameIndex;
    float3 skyBottom;      float aoRadius;

    uint  vertexBufferIndex;    // StructuredBuffer<GpuVertex>
    uint  skinBufferIndex;      // StructuredBuffer<uint2> (뼈 번호 4개, 가중치 4개)
    uint  materialBufferIndex;  // StructuredBuffer<GpuMaterial>
    uint  instanceBufferIndex;  // ByteAddressBuffer (프레임 업로드 영역)

    uint  shadowMapIndex;       // Texture2D<float>
    uint  heightmapIndex;       // Texture2D<float>
    uint  waterLevelIndex;      // Texture2D<float> 수면 높이 (물·용암. 액체가 없는 곳은 아주 낮은 값)
    uint  groundColorIndex;     // Texture2D<float4> 지면 색 지도 (선형)

    uint  heightmapWidth;
    uint  heightmapHeight;
    float heightCellSize;
    uint  terrainGridSize;      // 지형 격자 한 변 정점 수

    float2 heightOrigin;        // 높이맵 (0,0) 텍셀의 월드 xz
    float2 terrainGridOrigin;   // 지형 격자 (0,0)의 월드 xz (텍셀 격자에 맞춤)

    float2 viewportSize;
    uint  sectionPointCount;    // 단면 벽 한 변의 점 수
    uint  hdrIndex;             // 툰 결정 결과 (선형 HDR, 알파 0 = 하늘)

    uint  gAlbedoIndex;         // G버퍼: 기본색 (질감·정점색·뒷면색까지 반영)
    uint  gNormalIndex;         // G버퍼: 조명 법선 (위로 섞기·뒷면 뒤집기 반영)
    uint  gMaterialIndex;       // G버퍼: (재질 번호 + 1) | 종류 << 16 | 물체 번호 << 18 (0 = 하늘)
    uint  depthIndex;           // 깊이

    uint  visIndex;             // 가시성 (r = 드리운 그림자 1 트임, g = AO 1 트임, b = 풀잎끼리의 그림자 1 트임) — 잡음 제거 후
    uint  displayIndex;         // 합성 결과 (표시 공간)
    uint  bloomIndex;           // 블룸 (1/4 해상도)
    uint  tlasIndex;            // 레이 트레이싱 장면 (RaytracingAccelerationStructure)

    float2 bloomTexel;          // 1 / 블룸 해상도
    float bloomSigma;           // 1/4 해상도 픽셀 단위
    uint  debugView;            // 0 보통, 1 AO, 2 AO 띠, 3 그림자, 5 그림자 끈 최종, 6 명암 단계, 7 환경광, 8 주변 물체 색, 9 붓결, 10 외곽선 마스크, 11 외곽선 끔, 13 잎을 비쳐 드는 빛, 14 빛줄기 마스크, 15 붓 자국의 물감 두께, 16 붓 자국마다 다른 색 (확인용)

    uint  groundMaterial;       // 지형·단면 벽·물 재질 번호 (렌더러 내장)
    uint  sectionMaterial;
    uint  waterMaterial;
    uint  aoRays;               // 픽셀당 AO 레이 수

    uint  rayTracing;           // 1 = 레이 트레이싱 가시성, 0 = 그림자 맵 + 화면공간 AO
    float beamStrength;         // 빛줄기 세기 (숲 연출, 0 = 없음)
    float pixelScale;           // 거리 1m에서 한 픽셀의 세계 크기 = 2·tan(fovY/2) ÷ 화면 높이 (외곽선 두께)
    uint  outlineCrease;        // 1 = 안쪽 모서리에도 외곽선

    float2 gapOrigin;           // 틈 지도: 수관 아래 평면의 세계 xz 시작 (텍셀 격자에 고정)
    float gapSize;              // 한 변 길이(m)
    float gapPlaneY;            // 평면 높이 (큐브 지면 + 1.3m, 수관 아래)

    // 회화풍 툰 (기술/회화풍_셰이딩_계획.md)
    float3 ambientSky;     float sunEnergy;      // 위를 보는 면이 받는 환경광 색(세기 포함) / 빛 단계에 얹히는 햇빛의 양
    float3 ambientGround;  float vivid;          // 아래를 보는 면이 받는 환경광 색(세기 포함) / 전체 채도 배율
    float  bandT1;         float bandT2Scale;    // 명암 경계: 그늘↔중간의 빛값 / 중간↔빛 = bandT1 + bandT2Scale × sunIntensity
    float  bandSoft1;      float bandSoft2;      // 두 경계의 전이 폭 (ndl 단위, 재질 bandSoftness가 곱해진다)
    float  sunSoftTan;     float bounceStrength; // 해의 겉보기 반지름의 탄젠트 (반그림자 폭) / 지면에서 되비친 빛의 세기
    uint   bleedIndex;     float bleedStrength;  // 주변 물체 색 (AO 레이가 맞은 물체들의 평균색, 잡음 제거 후) / 그 세기
    float  shadeDepth;     float shadeChroma;    // 그늘 단계가 받는 환경광의 비율 (낮출수록 그늘이 깊다) / 그늘 단계의 채도 배율 (전체 채도 vivid가 더 곱해진다)
    float  hueShiftScale;  float bandTintScale;  // 명암 단계의 색상 이동 배율 (재질 hueShiftLit/Shade에 곱함) / 단계마다 더하는 따뜻한·차가운 색의 배율
    // 아케인풍 칠 (기술/아케인풍_렌더링_조사.md §5). 넷 다 0이면 이전 회화풍 그대로다.
    float  strokeStrength; float edgeLight;      // 붓 면·덧칠 색의 세기 (재질 strokeAmount에 곱함) / 볼록한 모서리에 긋는 빛의 세기
    float  handLine;       float skyPaint;       // 손 선 (굵기를 흔들고 빛 쪽을 가늘게) / 하늘의 붓 자국과 구름
    // 밤낮 (Game/GameClock)
    float  directLight;    float starStrength;   // 직사광(해·달)이 있는 정도: 해가 지고 달이 뜨는 사이에 0 / 밤하늘 별의 세기 (낮 0)
    // 액체 (물·용암)
    uint   liquidMapIndex; float lavaLight;      // 액체 지도 Texture2D<float4> (Common.hlsli LiquidMap) / 용암이 둘레를 비추는 빛의 세기
    uint   shaftMaskIndex; float shaftPad;       // 빛줄기 마스크 Texture2D<float2> (Shafts.hlsl: r = 빛줄기의 모양)
    // 붓 자국 그림 (Assets/Textures/BrushStrokes — 실제 붓 자국들. Common.hlsli StrokePaint)
    uint   strokeTexIndex; uint  strokeTexCount; // Texture2DArray<float>: 장마다 붓 자국 하나 (값 = 물감이 덮은 정도, 붓이 지나간 방향이 가로) / 장 수
    float  strokeTexture;  float strokePad;      // 붓 면의 칸에 붓 자국 그림을 찍는 정도 (0 = 끔: 이전처럼 각진 칸)
};

struct DrawConstants
{
    uint vertexOffset;          // 메시 풀 안 정점 시작
    uint instanceByteOffset;    // 업로드 영역 안 인스턴스 시작 (바이트)
    uint materialId;
    uint flags;                 // 재질 플래그 | DRAW_*
    uint bonesByteOffset;       // 업로드 영역 안 뼈 행렬 시작 (DRAW_SKINNED)
    uint pass;                  // 후처리 단계 번호 등
    uint source2;               // 후처리: 두 번째 원본 텍스처 번호
    uint originByteOffset;      // 업로드 영역 안 '서 있는 자세의 원점' 시작 (DRAW_REST_ORIGIN, 인스턴스마다 ORIGIN_STRIDE)
};

struct GpuVertex                // 40바이트
{
    float3 position;
    float3 normal;
    float2 uv;
    uint   color;               // RGBA8 선형. A = 예약(바람 가중치)
    uint   flow;                // 붓·결 방향 (물체 좌표의 단위 벡터, 10비트씩 + 비트 30 = 있음). 0 = 없음 → 면 위에서 위쪽
};

struct GpuMaterial              // 셰이딩목업 lib4.py toon()의 인자 + 회화풍 툰 값
{
    float3 baseColor;    float rimStrength;    // rim: 목업 기본 0.35
    float3 shadowTint;   float normalUpBlend;  // 그늘 색조 (밝기를 뺀 색 성분만 쓴다) / 법선을 위쪽으로 섞는 비율 (풀 0.8 등)
    float3 sectionColor; float outlineWidth;   // 단면색, 외곽선 두께(m)
    float3 outlineColor; uint  flags;
    float3 baseColor2;   float noiseScale;     // 질감 두 번째 색, 노이즈 크기
    float3 noiseStretch; uint  texMode;        // 물체 좌표 늘림 (나무판 결 1,1,8 등)
    float3 backColor;    float backMix;        // 얇은 것 뒷면 색과 섞는 비율 (잎 #B9C78E 0.45)
    float  aoStrength;   float specThreshold;  // AO가 환경광을 줄이는 세기 / 끊긴 하이라이트 (0 = 없음)
    float  emissive;     float aoDistance;     // AO 거리(m): 목업 AO 노드 Distance (풀 0.22, 땅 0.3, 잎 0.7, 기본 0.9)
    float  hueShiftLit;  float hueShiftShade;  // 색상 이동 최대각(rad): 빛 단계는 따뜻한 쪽, 그늘 단계는 차가운 쪽으로
    float  bandSoftness; float brushAmount;    // 명암 경계 전이 폭 배율 (1 = 기본, 인물 0.5) / 붓결 세기 (0 = 없음)
    float3 bounceColor;  float translucency;   // 이 재질이 주변에 되비치는 색 (정점색으로 칠하는 식물은 기본색이 흰색이라 따로 둔다) / 잎을 비쳐 드는 햇빛의 세기 (0 = 없음)
    float3 baseColor3;   float accent;         // 불규칙 색면의 셋째 색과 그 색이 얹히는 세기 (0 = 없음)
    float  brushScale;   float patchSoftness;  // 붓자국 크기 (1m에 몇 개) / 불규칙 색면의 경계 폭 (노이즈 값 단위)
    float  warp;         float veinStrength;   // 불규칙 색면의 윤곽을 뒤트는 세기 / 잎맥 세기 (식물, 0 = 없음)
    float  veinCount;    float variation;      // 측맥 수 (0 = 주맥만) / 개체별 색 변이 세기 (식물)
    float  strokeScale;  float strokeAmount;   // 붓 면: 1m에 붓 자국 칸이 몇 개인가 (0 = 없음 — 식물·물) / 칸마다 색과 법선을 흔드는 세기
    uint   albedoTexture; float grain;         // 기본색 텍스처: 바인드리스 번호 + 1 (0 = 없음). 색 = 기본색 × 정점색 × 텍스처 (Renderer::AddTexture가 내주는 값)
                                               // grain: 재질 얼룩을 정점의 결 방향(flow)으로 몇 배 늘이는가 (나무결. 0·1 = 늘이지 않음)
    float2 materialPad1;
};

// 인스턴스 = 3x4 월드 행렬 3행 (48바이트). world = float3(dot(r0,p), dot(r1,p), dot(r2,p)), p = (local, 1)
#define INSTANCE_STRIDE 48
// 뼈 행렬도 같은 3x4 배치
#define BONE_STRIDE 48
// 서 있는 자세(바람이 불기 전)의 인스턴스 원점: float4 하나 (xyz. w는 쓰지 않음)
#define ORIGIN_STRIDE 16

#ifdef __cplusplus
}
#undef ROW_MAJOR
#endif

#endif
