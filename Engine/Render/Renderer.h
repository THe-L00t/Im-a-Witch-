// Renderer.h — 디오라마 큐브 렌더러.
//
// 프레임 순서 (셰이딩 기준: 기술/회화풍_셰이딩_계획.md, 기술/아케인풍_렌더링_조사.md. 마무리 보정만 post_s1.py):
//   0. 품질 단계 고르기: 프레임 시간이 목표를 넘으면 내부 렌더 해상도를 낮추고, 낮은 단계에서는 AO 레이도 줄인다 (UpdateQuality).
//   1. 보이는 인스턴스 모으기 (큐브와 겹치는 격자 칸만) → 메시·재질별로 묶어 업로드 영역에 행렬 기록.
//      바람에 움직이는 식물은 이번 프레임의 행렬을 받는다 (Wind.h). 레이 트레이싱 장면도 같은 행렬을 쓴다.
//      뼈대 캐릭터는 뼈 행렬도 업로드 영역에 쓰고 부위마다 한 번씩 그린다.
//   2. 가시성 준비: 레이 트레이싱 장면(TLAS). 레이 트레이싱이 없거나 빛 기둥 자리를 찾는 프레임에는
//      해(밤에는 달) 방향 직교 그림자 맵 하나 (큐브 범위에 딱 맞추고 텍셀 단위로 고정해 떨림 없음).
//   3. 본 패스 = G버퍼 (기본색 = 재질색 × 정점색 × 텍스처, 조명 법선, 재질 번호·종류·물체 번호).
//      지형 윗면 → 큐브 옆면 단면 벽(물·용암층 포함) → 수면(물·용암, 액체 지도의 흐름을 따라간다) → 인스턴스·캐릭터
//      모든 픽셀은 큐브 밖이면 버린다. 닫힌 고체는 잘린 자리에 뒷면을 단면색으로 칠해 단면을 채운다.
//   4. 가시성(그림자·AO·주변 물체 색: 레이 트레이싱, 없으면 그림자 맵 + 화면공간 AO) → 잡음 제거 3번
//      → 툰 결정(회화풍 툰: 명암 3단, 색을 가진 환경광, 색상 이동, 붓결. 아케인풍 칠: 붓 자국 칸마다 한 면·한 색 — 기술/아케인풍_렌더링_조사.md §7.5)
//      → 외곽선(집·소품·인물만, G버퍼에서 가장자리를 찾아 긋는 화면 패스. 역방향 껍질은 쓰지 않는다)
//   5. 합성(하늘, 표시 공간) → 숲의 빛줄기(수관 틈 마스크를 시선 따라 적분해 스크린으로 얹는다 — Shafts.hlsl) → 블룸(1/4) → 마무리 보정(분할톤·리프트·비네트. 내부 해상도를 화면 크기로 늘린다) → 백버퍼
#pragma once

#include "../Core/Common.h"
#include "../../Shaders/Shared.hlsli"
#include "Mesh.h"
#include "InstanceGrid.h"
#include "Diorama.h"
#include "Heightfield.h"
#include "RayTracing.h"
#include "LightShafts.h"
#include "Texture.h"
#include "Wind.h"

namespace witch
{
    namespace rhi { class Device; }

    struct Lighting
    {
        DirectX::XMFLOAT3 lightDir{ 0, -1, 0 };      // 빛이 나아가는 방향 (해 또는 달)
        float             lightIntensity = 1.25f;    // 빛값 = intensity × ndl × 그림자 + ambient (경계 0.40)
        float             ambient = 0.22f;
        DirectX::XMFLOAT3 litColor{ 1.07f, 1.0f, 0.90f };   // 빛 받는 면 곱 (목업 LIT)
        DirectX::XMFLOAT3 shadeColor{ 1, 1, 1 };     // 그늘 쪽 곱
        DirectX::XMFLOAT3 skyTop{ 0.24f, 0.38f, 0.72f }, skyMid{ 0.6f, 0.69f, 0.85f }, skyBottom{ 0.88f, 0.78f, 0.68f };
        float             dayFactor = 1.0f;
        float             directLight = 1.0f;        // 직사광(해·달)이 있는 정도. 해가 지고 달이 뜨는 사이에 0 → 그동안 드리운 그림자가 사라진다
        float             starlight = 0.0f;          // 별이 보이는 정도 (0 낮 ~ 1 밤)
        // 회화풍 툰: 환경광은 색을 가진 빛 (세기 포함). 위를 보는 면 = 하늘빛, 아래를 보는 면 = 지면에서 되비친 빛.
        DirectX::XMFLOAT3 ambientSky{ 0.688f, 0.728f, 0.80f };      // (0.86, 0.91, 1.00) × 0.80
        DirectX::XMFLOAT3 ambientGround{ 0.55f, 0.506f, 0.44f };    // (1.00, 0.92, 0.80) × 0.55
        float             sunEnergy = 0.50f;   // 빛 단계에 얹히는 햇빛의 양 (환경광 대비)
        float             vivid = 1.20f;       // 전체 채도 배율
    };

    struct ModelPart
    {
        uint32_t mesh = 0;
        uint32_t material = 0;
    };

    // 뼈대로 움직이는 캐릭터 한 명: 월드 행렬 + 부위들 + 이번 프레임 뼈 행렬
    struct SkinnedDraw
    {
        Instance                              transform;   // rows만 쓰고 mesh·material은 무시
        const std::vector<ModelPart>*         parts = nullptr;
        const std::vector<DirectX::XMFLOAT4>* boneRows = nullptr;   // 뼈마다 3행
    };

    struct SceneView
    {
        const DioramaCube*           cube = nullptr;
        const DioramaCamera*         camera = nullptr;
        const InstanceGrid*          world = nullptr;
        const std::vector<Instance>* dynamicInstances = nullptr;   // 움직이는 소품 등
        const std::vector<SkinnedDraw>* skinned = nullptr;         // 주인공·NPC
        Lighting lighting;
        float    time = 0.0f;
    };

    struct RenderStats
    {
        uint32_t visibleInstances = 0;
        uint32_t drawCalls = 0;
        uint64_t triangles = 0;
        float    cpuBatchMs = 0.0f;    // 보이는 인스턴스를 모아 묶는 데 든 CPU 시간
        float    cpuRecordMs = 0.0f;   // 한 프레임 명령을 기록하는 데 든 CPU 시간 (묶기 포함)
        int      quality = 0;          // 이번 프레임의 품질 단계 (0 = 가장 좋음)
        uint32_t renderWidth = 0, renderHeight = 0;   // 내부 렌더 해상도
    };

    // 렌더러 조절값. 렌더러 본체(자원·패스)와 섞이지 않게 한데 모았다.
    struct RenderSettings
    {
        uint32_t debugView = 0;   // 0 보통, 1 AO, 2 AO 띠, 3 그림자, 10 외곽선 마스크, 11 외곽선 끔
        uint32_t aoRays = 4;      // 픽셀당 AO 레이 (레이 트레이싱일 때, 가장 좋은 품질 단계에서). 16개와 화면이 구분되지 않는다 (기술/그림자_AO.md §4)
        bool     useRayTracing = true;   // 지원되면 레이 트레이싱 가시성 (false = 그림자 맵 + 화면공간 AO)
        float    beamStrength = 1.0f;    // 숲의 빛줄기 세기 (게임이 숲 연출에 따라 정함, 0 = 끔)
        bool     outlineCrease = true;   // 안쪽 모서리에도 외곽선 (false = 물체 사이 선만)
        // 명암 단계 (회화풍 툰): 경계와 전이 폭
        float    bandT1 = 0.40f;         // 그늘↔중간 경계의 빛값
        float    bandT2Scale = 0.44f;    // 중간↔빛 경계 = bandT1 + bandT2Scale × 해 세기 (낮: ndl 0.58)
        float    bandSoft1 = 0.06f, bandSoft2 = 0.10f;   // 전이 폭 (ndl 단위)
        // 그늘 표현 (사용자 지시 2026-12-12: 아케인의 그림자 표현을 프로젝트에 적용).
        //   아케인은 그늘을 밝기로 가른다: 제작진 텍스처 그림 10곳을 재니 빛↔그늘의 색상각 차 11° 안쪽(가운데 6°),
        //   채도 비 0.69~1.36(가운데 0.93), 밝기 차 0.07~0.25 (기술/아케인풍_렌더링_조사.md §2.12).
        //   그래서 색상 이동과 더하는 색을 줄이고, 그늘의 채도를 올리고, 그늘을 더 깊게 했다. 그늘에서도 재질의 제 색이 남는다
        //   (식물을 색으로도 구분해야 하는 조건과 맞는다). 이 값에서 잰 결과: 풀 밝기 차 0.198 · 채도 비 0.68 · 색상각 차 6°.
        //   이전 값(색으로 가르던 회화풍)은 실행 인자 --style painterly: 깊이 0.60, 채도 1.00, 색상 이동 1.0, 더하는 색 1.0.
        float    shadeDepth = 0.40f;     // 그늘 단계가 받는 환경광의 비율: 낮출수록 그늘이 깊다
        float    shadeChroma = 1.30f;    // 그늘 단계의 채도 배율 (중간 1.25, 빛 1.10). 그늘이 탁해지지 않게 빛 쪽보다 높게 둔다
        float    hueShiftScale = 0.35f;  // 명암 단계의 색상 이동 배율 (재질의 hueShiftLit/Shade에 곱한다). 1 = 재질 값 그대로
        float    bandTintScale = 0.5f;   // 단계마다 더하는 따뜻한·차가운 색의 배율
        // 아케인풍 칠 (사용자 지시 2026-12-12, 기술/아케인풍_렌더링_조사.md §5). 조명 값은 건드리지 않고 "칠"만 바꾼다.
        //   식물에는 걸지 않는다 — 1000종에 가까운 식물이 형태와 색으로 구분되어야 한다 (모든 식물이 채집 대상).
        //   넷 다 0이면 이전 회화풍이다 (실행 인자 --style painterly).
        float    strokeStrength = 1.0f;  // 붓 면·덧칠 색: 표면을 붓 자국 칸으로 나눠 칸마다 한 면으로 칠한다 (재질 strokeScale/strokeAmount)
        float    edgeLight = 1.0f;       // 볼록한 모서리에 긋는 빛 (0 = 없음)
        float    handLine = 1.0f;        // 손 선: 외곽선 굵기를 흔들고 빛 받는 쪽을 가늘게 (0 = 고른 굵기)
        float    skyPaint = 1.0f;        // 하늘의 붓 자국과 구름 (0 = 그라데이션만)
        // 붓 자국 그림 (사용자 지시 2026-12-14: 사용자가 고른 실제 붓 자국 텍스처를 붓 면에 적용).
        //   붓 면의 칸마다 실제 붓 자국 하나를 찍는다 → 칸이 각진 다각형이 아니라 붓 자국의 모양(끊기는 끝, 붓털 결)이 된다.
        //   0 = 끔 (이전처럼 각진 칸). 그림이 없으면(SetBrushStrokes를 부르지 않았으면) 이 값과 상관없이 꺼진다.
        float    strokeTexture = 1.0f;
        float    starStrength = 1.0f;    // 밤하늘 별의 세기 (0 = 끔). 언제 보이는지는 Lighting.starlight가 정한다
        // 목표 프레임 지키기 (사용자 지시 2026-12-12: FHD, RTX 20 계열 이상에서 60프레임 — 기획안 11.3 C2·C3).
        //   프레임 시간이 목표를 넘으면 품질 단계를 한 칸씩 낮춘다: 내부 렌더 해상도를 낮추고 (화면 크기로 늘려 그린다),
        //   낮은 단계에서는 AO 레이 수도 줄인다. 여유가 생기면 다시 올린다. 단계 표는 Renderer.cpp kQuality.
        float    targetFrameMs = 1000.0f / 60.0f;   // 0 = 자동 조절 끔
        int      qualityLevel = -1;      // -1 = 자동. 0 이상 = 그 단계로 고정 (0 = 가장 좋음)
        // 바람 (사용자 지시 2026-12-13: 식물이 바람에 흔들린다. 나무는 잎과 가지까지만). Wind.h
        WindSettings wind;
        float    lavaLight = 1.0f;       // 용암이 둘레를 비추는 빛의 세기 (0 = 끔)
        float    sunSoftDeg = 0.3f;      // 해의 겉보기 반지름(도): 클수록 드리운 그림자의 가장자리가 넓게 번진다.
                                         // 1.2°에서는 잎 그림자가 형체 없이 번졌다 → 모양이 읽히는 0.3°로
        float    bounceStrength = 0.35f; // 지면에서 되비친 빛의 세기
        float    bleedStrength = 1.0f;   // 주변 물체 색 반사의 세기
        // 조정용 덮어쓰기 (음수 = 조명 값 그대로)
        float    vividOverride = -1.0f, sunEnergyOverride = -1.0f, ambientScale = 1.0f;
    };

    class Renderer
    {
    public:
        void Initialize(rhi::Device& device, const std::wstring& shaderDir);
        void Shutdown();
        void Resize(uint32_t width, uint32_t height);

        uint32_t AddMesh(const MeshData& data);                  // 메시 번호
        const MeshHandle& Mesh(uint32_t id) const { return m_meshes[id]; }
        uint32_t AddMaterial(const gpu::GpuMaterial& material); // 재질 번호
        // 텍스처를 GPU에 올린다 (밉은 여기서 만든다). 돌려주는 값을 재질의 albedoTexture에 넣는다 (0 = 텍스처 없음).
        uint32_t AddTexture(const TextureData& data);
        DirectX::XMFLOAT3 TextureAverage(uint32_t texture) const;   // 그 텍스처의 평균색 (선형) — 재질 bounceColor를 정할 때
        const gpu::GpuMaterial& Material(uint32_t id) const { return m_materials[id]; }
        // 그 메시가 바람에 움직이는 방식 (풀·꽃 = 기울임, 나무의 가지 묶음 = 붙는 점에서 돌기). 정하지 않은 메시는 움직이지 않는다.
        void SetMeshWind(uint32_t mesh, const MeshWind& wind);
        // 붓 자국 그림들을 올린다. 붓 면이 칸마다 하나씩 골라 찍는다 (Common.hlsli StrokePaint).
        //   모두 같은 크기여야 하고, R 채널 = 물감이 덮은 정도 (흰색 = 물감), 붓이 지나간 방향이 가로, 테두리는 검정.
        void SetBrushStrokes(const std::vector<TextureData>& strokes);
        uint32_t BrushStrokeCount() const { return m_strokeCount; }

        // 지형 지정. 큐브 크기로 지형 격자·단면 벽 크기가 정해진다.
        // waterLevel·groundColor·liquid는 높이맵과 같은 크기 (수면 높이 / 지면 색 RGBA8 선형 /
        // 액체 지도 RGBA8: r·g = 흐름 속도 x·z (128 = 멈춤, ±2m/s), b = 종류 (0 물, 255 용암). a는 여기서 채운다 — 용암빛이 닿는 정도).
        // liquid가 비어 있으면 전부 멈춘 물이다.
        void SetTerrain(const Heightfield& heightfield, float cubeHalfSize,
                        const std::vector<float>& waterLevel, const std::vector<uint32_t>& groundColor,
                        const std::vector<uint32_t>& liquid = {});

        // Device::BeginFrame이 연 명령 목록에 한 프레임을 기록한다 (백버퍼까지).
        void Render(ID3D12GraphicsCommandList* cl, const SceneView& view);
        const RenderStats& Stats() const { return m_stats; }
        RenderSettings settings;   // 조절값 묶음. 게임이 프레임마다 바꿔도 된다
        float    CanopyClosure() const { return m_shafts.CanopyClosure(); }
        bool     RayTracingActive() const { return m_rt; }

    private:
        struct DrawBatch
        {
            uint32_t mesh, material, flags;
            uint32_t instanceByteOffset, instanceCount;
            uint32_t bonesByteOffset;
            uint32_t originByteOffset;   // 서 있는 자세의 원점들 (DRAW_REST_ORIGIN일 때만 읽는다)
        };

        struct Target
        {
            ComPtr<ID3D12Resource> resource;
            D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
            uint32_t srv = 0xFFFFFFFF;
            uint32_t width = 0, height = 0;
        };

        void CreateRootSignature();
        void CreatePipelines(const std::wstring& shaderDir);
        void CreateTargets();
        void ReleaseTargets();
        void MakeTarget(Target& t, DXGI_FORMAT format, uint32_t w, uint32_t h);
        void FreeTarget(Target& t);
        // 한 프레임을 그리는 동안 패스들이 함께 보는 값
        struct FrameContext
        {
            const SceneView*     view = nullptr;
            gpu::FrameConstants  constants{};
            LightShafts::Params  shafts;
            bool rayTraced = false;      // 이번 프레임 가시성을 레이 트레이싱으로 계산한다
            bool detectBeams = false;    // 이번 프레임에 틈 지도를 CPU로 읽어 수관 그늘 비율을 다시 잰다
            D3D12_RESOURCE_STATES depthState = D3D12_RESOURCE_STATE_DEPTH_WRITE;   // 깊이 버퍼의 지금 상태
        };

        void BuildBatches(const SceneView& view);
        // 이번 프레임의 인스턴스 행렬을 out(3행)에 쓴다: 바람에 움직이는 메시는 움직인 행렬, 그 밖은 그대로.
        // 돌려주는 값 = 그 묶음에 얹을 그리기 플래그: 전단이 들었으면 DRAW_SWAY, 붙는 점에서 돌았으면 DRAW_REST_ORIGIN, 그대로면 0.
        uint32_t FrameRows(const Instance& in, DirectX::XMFLOAT4* out) const;
        void ComputeShadowMatrix(const SceneView& view, DirectX::XMFLOAT4X4& out, float& texelWorld) const;
        void DrawBatches(ID3D12GraphicsCommandList* cl, bool shadowPass);
        void DrawTerrain(ID3D12GraphicsCommandList* cl, bool shadowPass);
        // dst2·source2: 두 타깃에 함께 쓰는 패스 (가시성 + 주변 물체 색)
        void FullscreenPass(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso, Target& dst,
                            uint32_t source = 0, uint32_t pass = 0, Target* dst2 = nullptr, uint32_t source2 = 0);

        // Render()의 단계들 (프레임 순서는 이 파일 머리 주석)
        void FillFrameConstants(FrameContext& f);                                   // 프레임 상수 + 빛 기둥 갱신
        void PassVisibilityInputs(ID3D12GraphicsCommandList* cl, FrameContext& f);  // 레이 트레이싱 장면 또는 그림자 맵
        void PassGBuffer(ID3D12GraphicsCommandList* cl, FrameContext& f);           // 본 패스
        void PassLighting(ID3D12GraphicsCommandList* cl, FrameContext& f);          // 가시성 → 잡음 제거 → 툰 결정 → 외곽선
        void PassShafts(ID3D12GraphicsCommandList* cl, FrameContext& f);            // 숲의 빛줄기
        void PassPost(ID3D12GraphicsCommandList* cl, FrameContext& f);              // 합성 → 블룸 → 마무리 (백버퍼)

        rhi::Device* m_device = nullptr;
        ComPtr<ID3D12RootSignature> m_rootSignature;
        ComPtr<ID3D12PipelineState> m_psoMesh, m_psoMeshSolid, m_psoShadow,
                                    m_psoTerrain, m_psoTerrainShadow, m_psoSection, m_psoWater,
                                    m_psoVisRT, m_psoVisRaster, m_psoDenoise, m_psoResolve, m_psoEdge, m_psoGapMap, m_psoGapMapRT, m_psoShaftBlur, m_psoShaftBlend, m_psoShafts,
                                    m_psoComposite, m_psoBright, m_psoBlur, m_psoFinal;

        MeshPool                       m_meshPool;
        std::vector<MeshHandle>        m_meshes;
        std::vector<gpu::GpuMaterial>  m_materials;
        ComPtr<ID3D12Resource>         m_materialBuffer;
        uint32_t                       m_materialSrv = 0;
        static constexpr uint32_t      kMaxMaterials = 4096;
        struct TextureEntry
        {
            ComPtr<ID3D12Resource> resource;
            uint32_t               srv = 0;
            DirectX::XMFLOAT3      average{ 1, 1, 1 };
        };
        std::vector<TextureEntry>      m_textures;
        ComPtr<ID3D12Resource>         m_strokeTex;          // 붓 자국 그림: Texture2DArray R8, 장마다 붓 자국 하나
        uint32_t                       m_strokeSrv = 0, m_strokeCount = 0;

        // 렌더 타깃
        Target m_gAlbedo, m_gNormal, m_gMaterial;     // G버퍼
        Target m_visA, m_visB;                       // 가시성 (그림자, AO) — 잡음 제거 주고받기
        Target m_bleedA, m_bleedB;                   // 주변 물체 색 — 가시성과 함께 쓰고 함께 거른다
        Target m_hdr, m_display, m_bloomA, m_bloomB;
        Target m_gapMap;                             // 틈 지도 128×128: 수관 아래 평면에서 해가 보이는 곳
        Target m_shaftTmp, m_shaftTmp2, m_shaftMask; // 빛줄기 마스크: 틈 지도를 흐린 것 둘 → 빛줄기의 모양 (Shafts.hlsl)
        int64_t m_shaftStep = -1;                    // -1 = 마스크를 아직 만든 적 없음
        float   m_shaftTime = 0.0f;                  // 마스크를 마지막으로 갱신한 때
        DirectX::XMFLOAT2 m_shaftOrigin{ 0, 0 };     // 그때의 지도 시작 자리
        LightShafts m_shafts;
        uint64_t m_frame = 0;
        ComPtr<ID3D12Resource> m_depth, m_shadow;
        D3D12_CPU_DESCRIPTOR_HANDLE m_depthDsv{}, m_shadowDsv{};
        uint32_t m_depthSrv = 0xFFFFFFFF, m_shadowSrv = 0xFFFFFFFF;
        uint32_t m_width = 0, m_height = 0;           // 내부 렌더 해상도 (품질 단계에 따라 화면보다 작을 수 있다)
        uint32_t m_outWidth = 0, m_outHeight = 0;     // 화면(백버퍼) 크기
        // 품질 자동 조절
        void UpdateQuality();
        void ApplyRenderSize();
        int    m_quality = 0;
        double m_lastRenderMs = 0.0, m_frameEma = 0.0, m_lastQualityChangeMs = 0.0, m_lastRaiseMs = -1e12, m_raiseWaitMs = 300000.0;
        int    m_overFrames = 0, m_settleFrames = 120;

        // 지형
        ComPtr<ID3D12Resource> m_heightTexture, m_waterTexture, m_groundTexture, m_liquidTexture;
        uint32_t   m_heightSrv = 0xFFFFFFFF, m_waterSrv = 0xFFFFFFFF, m_groundSrv = 0xFFFFFFFF, m_liquidSrv = 0xFFFFFFFF;
        const Heightfield* m_heightfield = nullptr;
        MeshHandle m_terrainGrid{}, m_sectionStrip{};
        uint32_t   m_terrainGridSize = 0, m_sectionPoints = 0;

        // 레이 트레이싱
        bool            m_rt = false;
        RayTracingScene m_rtScene;
        uint32_t        m_matGround = 0, m_matSection = 0, m_matWater = 0;   // 내장 재질

        // 프레임 데이터
        std::vector<const Instance*> m_visible;
        std::vector<std::pair<uint64_t, const Instance*>> m_sortKeys;   // 묶음 정렬용 (키, 인스턴스)
        std::vector<DrawBatch>       m_batches;
        // 큐브 밖 그림자 투사체: 그리지는 않지만 그림자는 드리우는 큰 물체 (큐브 둘레 12m, 크기 0.8m 이상)
        std::vector<const Instance*> m_casters, m_gatherTemp, m_rtInstances;
        // 이번 프레임의 인스턴스 행렬 (인스턴스마다 3행). 화면과 레이 트레이싱 장면이 같은 것을 쓴다.
        std::vector<DirectX::XMFLOAT4> m_visibleRows, m_casterRows, m_rtRows;
        std::vector<DirectX::XMFLOAT4> m_restOrigins;   // 보이는 인스턴스마다 서 있는 자세의 원점 (바람에 도는 가지 묶음의 무늬 어긋남용)
        std::vector<MeshWind>        m_meshWind;   // 메시 번호별
        WindField                    m_wind;
        std::vector<DrawBatch>       m_casterBatches;
        RenderStats                  m_stats;
    };
}
