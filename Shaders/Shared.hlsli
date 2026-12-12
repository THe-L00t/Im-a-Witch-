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
#define TEX_NOISE3   1          // 셰이딩 규칙 7: 노이즈를 3단 색면(CONSTANT)으로
#define TEX_NOISE    2          // 노이즈 부드러운 섞임 (물)

// G버퍼 픽셀 종류 (gMaterial 상위 16비트)
#define PIXEL_LIT      0        // 툰 명암
#define PIXEL_SECTION  1        // 큐브에 잘린 고체 단면 (위치 = 시선이 큐브에 들어온 점)
#define PIXEL_UNLIT    2        // 외곽선·발광: 기본색 그대로

// 그리기 플래그 (DrawConstants.flags, 재질 플래그와 함께 씀)
#define DRAW_SKINNED      0x100 // 뼈대 변형 (bonesByteOffset에 3x4 행렬들)

// 그림자 맵 크기
#define SHADOW_MAP_SIZE 4096

struct FrameConstants
{
    ROW_MAJOR float4x4 viewProj;
    ROW_MAJOR float4x4 invViewProj;
    ROW_MAJOR float4x4 lightViewProj;

    float3 cameraPos;      float time;
    float3 sunDir;         float sunIntensity;   // sunDir = 빛이 나아가는 방향. 빛값 = intensity × ndl × 그림자 + ambient
    float3 litColor;       float ambient;        // litColor = 빛 받는 면 곱 (목업 LIT 1.07,1.0,0.90)
    float3 shadeColor;     float dayFactor;      // shadeColor = 그늘 쪽 곱 (낮 1, 밤 푸름)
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
    uint  waterLevelIndex;      // Texture2D<float> 수면 높이 (물 없는 곳은 아주 낮은 값)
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
    uint  gMaterialIndex;       // G버퍼: (재질 번호 + 1) | 종류 << 16 (0 = 하늘)
    uint  depthIndex;           // 깊이

    uint  visIndex;             // 가시성 (r = 그림자 1 트임, g = AO 1 트임) — 잡음 제거 후
    uint  displayIndex;         // 합성 결과 (표시 공간)
    uint  bloomIndex;           // 블룸 (1/4 해상도)
    uint  tlasIndex;            // 레이 트레이싱 장면 (RaytracingAccelerationStructure)

    float2 bloomTexel;          // 1 / 블룸 해상도
    float bloomSigma;           // 1/4 해상도 픽셀 단위
    uint  debugView;            // 0 보통, 1 AO, 2 AO 띠, 3 그림자, 5 그림자 끈 최종 (확인용)

    uint  groundMaterial;       // 지형·단면 벽·물 재질 번호 (렌더러 내장)
    uint  sectionMaterial;
    uint  waterMaterial;
    uint  aoRays;               // 픽셀당 AO 레이 수

    uint  rayTracing;           // 1 = 레이 트레이싱 가시성, 0 = 그림자 맵 + 화면공간 AO
    float beamStrength;         // 빛 기둥 세기 (숲 연출, 0 = 없음)
    uint  padA, padB;

    float2 gapOrigin;           // 틈 지도: 수관 아래 평면의 세계 xz 시작 (텍셀 격자에 고정)
    float gapSize;              // 한 변 길이(m)
    float gapPlaneY;            // 평면 높이 (큐브 지면 + 1.3m, 수관 아래)
};

struct DrawConstants
{
    uint vertexOffset;          // 메시 풀 안 정점 시작
    uint instanceByteOffset;    // 업로드 영역 안 인스턴스 시작 (바이트)
    uint materialId;
    uint flags;                 // 재질 플래그 | DRAW_*
    uint bonesByteOffset;       // 업로드 영역 안 뼈 행렬 시작 (DRAW_SKINNED)
    uint pass;                  // 후처리 단계 번호 등
    uint pad0, pad1;
};

struct GpuVertex                // 36바이트
{
    float3 position;
    float3 normal;
    float2 uv;
    uint   color;               // RGBA8 선형. A = 예약(바람 가중치)
};

struct GpuMaterial              // 셰이딩목업 lib4.py toon()의 인자를 그대로 옮김
{
    float3 baseColor;    float rimStrength;    // rim: 목업 기본 0.35
    float3 shadowTint;   float normalUpBlend;  // 법선을 위쪽으로 섞는 비율 (풀 0.8 등)
    float3 sectionColor; float outlineWidth;   // 단면색, 외곽선 두께(m)
    float3 outlineColor; uint  flags;
    float3 baseColor2;   float noiseScale;     // 질감 두 번째 색, 노이즈 크기
    float3 noiseStretch; uint  texMode;        // 물체 좌표 늘림 (나무판 결 1,1,8 등)
    float3 backColor;    float backMix;        // 얇은 것 뒷면 색과 섞는 비율 (잎 #B9C78E 0.45)
    float  aoStrength;   float specThreshold;  // AO 띠 세기 / 끊긴 하이라이트 (0 = 없음)
    float  emissive;     float aoDistance;     // AO 거리(m): 목업 AO 노드 Distance (풀 0.22, 땅 0.3, 잎 0.7, 기본 0.9)
};

// 빛 기둥 정점 (프레임 업로드 영역): 위치 + 세기
#define BEAM_VERTEX_STRIDE 16

// 인스턴스 = 3x4 월드 행렬 3행 (48바이트). world = float3(dot(r0,p), dot(r1,p), dot(r2,p)), p = (local, 1)
#define INSTANCE_STRIDE 48
// 뼈 행렬도 같은 3x4 배치
#define BONE_STRIDE 48

#ifdef __cplusplus
}
#undef ROW_MAJOR
#endif

#endif
