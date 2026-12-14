#include "Renderer.h"
#include "../RHI/Device.h"
#include "../RHI/D3D12Helpers.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

using namespace DirectX;

namespace witch
{
    namespace
    {
        constexpr DXGI_FORMAT kHdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
        constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;
        constexpr uint32_t kGapMapSize = LightShafts::kGridSize;
        constexpr DXGI_FORMAT kVisFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;   // 드리운 그림자, AO, 풀잎끼리의 그림자
        constexpr DXGI_FORMAT kBleedFormat = DXGI_FORMAT_R11G11B10_FLOAT;   // 주변 물체 색

        double NowMs()
        {
            static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
            LARGE_INTEGER t;
            QueryPerformanceCounter(&t);
            return double(t.QuadPart) * 1000.0 / double(freq.QuadPart);
        }

        void SetViewport(ID3D12GraphicsCommandList* cl, uint32_t width, uint32_t height)
        {
            const D3D12_VIEWPORT vp{ 0, 0, float(width), float(height), 0, 1 };
            const D3D12_RECT sc{ 0, 0, LONG(width), LONG(height) };
            cl->RSSetViewports(1, &vp);
            cl->RSSetScissorRects(1, &sc);
        }

        std::vector<uint8_t> ReadFileBytes(const std::wstring& path)
        {
            std::ifstream f(path, std::ios::binary | std::ios::ate);
            if (!f)
                throw std::runtime_error("Cannot open shader file: " + WideToUtf8(path));
            std::vector<uint8_t> data(static_cast<size_t>(f.tellg()));
            f.seekg(0);
            f.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
            return data;
        }
    }

    // ────────────────────────────────────────────────────────────── 초기화

    void Renderer::Initialize(rhi::Device& device, const std::wstring& shaderDir)
    {
        m_device = &device;
        m_meshPool.Initialize(device, 1u << 21, 1u << 23);   // 정점 200만, 인덱스 800만

        m_materialBuffer = device.CreateBuffer(UINT64(kMaxMaterials) * sizeof(gpu::GpuMaterial));
        m_materialSrv = device.CreateStructuredSrv(m_materialBuffer.Get(), kMaxMaterials, sizeof(gpu::GpuMaterial));

        m_rt = device.RayTracingSupported();
        // 지형·단면 벽·물 내장 재질 (scene_s1.py: ground tint, ao 0.3 / aostr 0.4, water spec)
        {
            gpu::GpuMaterial g{};
            g.baseColor = g.baseColor2 = g.sectionColor = { 1, 1, 1 };
            g.shadowTint = { 0.60f, 0.64f, 0.86f };
            g.noiseStretch = { 1, 1, 1 };
            g.aoStrength = 0.4f;
            g.aoDistance = 0.3f;
            g.hueShiftLit = XMConvertToRadians(12.0f);     // 풀 아래 흙·낙엽: 식물과 일반 재질의 중간
            g.hueShiftShade = XMConvertToRadians(11.0f);
            g.bandSoftness = 1.0f;
            g.brushScale = 2.2f;                           // 지면: 큰 붓자국 (45cm)
            g.brushAmount = 1.0f;
            g.strokeScale = 3.5f;                          // 붓 면: 지면·단면은 큰 칸 (약 30cm)
            g.strokeAmount = 0.6f;
            m_matGround = AddMaterial(g);
            m_matSection = AddMaterial(g);
            gpu::GpuMaterial w = g;
            w.shadowTint = { 0.62f, 0.70f, 0.90f };
            w.aoStrength = 0.0f;
            w.aoDistance = 0.0f;
            w.specThreshold = 0.9985f;    // 끊긴 점 하이라이트
            w.hueShiftLit = XMConvertToRadians(6.0f);
            w.hueShiftShade = XMConvertToRadians(8.0f);
            w.bounceColor = { 0.19f, 0.38f, 0.60f };       // 물이 되비치는 색 (#79A6CC)
            w.brushScale = 1.5f;
            w.brushAmount = 0.5f;
            w.strokeScale = 0.0f;                          // 물에는 붓 면이 없다
            w.strokeAmount = 0.0f;
            m_matWater = AddMaterial(w);
        }
        CreateRootSignature();
        CreatePipelines(shaderDir);
        if (m_rt)
            m_rtScene.Initialize(device, m_meshPool);
        m_shafts.Initialize(device);
        m_outWidth = m_width = device.Width();
        m_outHeight = m_height = device.Height();
        CreateTargets();
        LogLine(L"[render] 초기화 완료");
    }

    void Renderer::Shutdown()
    {
        ReleaseTargets();
    }

    void Renderer::CreateRootSignature()
    {
        D3D12_ROOT_PARAMETER1 params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;   // b0 DrawConstants
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.Num32BitValues = sizeof(gpu::DrawConstants) / 4;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;               // b1 FrameConstants
        params[1].Descriptor.ShaderRegister = 1;
        params[1].Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_STATIC_SAMPLER_DESC samplers[5]{};
        auto sampler = [](UINT reg, D3D12_FILTER filter, D3D12_TEXTURE_ADDRESS_MODE mode)
        {
            D3D12_STATIC_SAMPLER_DESC s{};
            s.Filter = filter;
            s.AddressU = s.AddressV = s.AddressW = mode;
            s.MaxLOD = D3D12_FLOAT32_MAX;
            s.ShaderRegister = reg;
            s.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            s.MaxAnisotropy = 1;
            return s;
        };
        samplers[0] = sampler(0, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_WRAP);
        samplers[1] = sampler(1, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
        samplers[2] = sampler(2, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
        samplers[3] = sampler(3, D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_BORDER);
        samplers[3].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        samplers[3].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
        samplers[4] = sampler(4, D3D12_FILTER_ANISOTROPIC, D3D12_TEXTURE_ADDRESS_MODE_WRAP);   // 재질 텍스처
        samplers[4].MaxAnisotropy = 8;

        D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
        desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        desc.Desc_1_1.NumParameters = 2;
        desc.Desc_1_1.pParameters = params;
        desc.Desc_1_1.NumStaticSamplers = 5;
        desc.Desc_1_1.pStaticSamplers = samplers;
        desc.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED;

        ComPtr<ID3DBlob> blob, errors;
        HRESULT hr = D3D12SerializeVersionedRootSignature(&desc, &blob, &errors);
        if (FAILED(hr))
        {
            std::string msg = "Root signature serialize failed";
            if (errors) msg += "\n" + std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            throw HrError(hr, msg);
        }
        WITCH_CHECK(m_device->Native()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                            IID_PPV_ARGS(&m_rootSignature)));
    }

    void Renderer::CreatePipelines(const std::wstring& shaderDir)
    {
        struct PsoDesc
        {
            const wchar_t* vs;
            const wchar_t* ps;          // nullptr = 깊이만
            D3D12_CULL_MODE cull = D3D12_CULL_MODE_NONE;
            DXGI_FORMAT rtv[3] = { kHdrFormat, kHdrFormat, DXGI_FORMAT_R32_UINT };   // 본 패스 = G버퍼
            UINT rtvCount = 3;
            DXGI_FORMAT dsv = kDepthFormat;
            bool depthTest = true, depthWrite = true;
            bool additive = false;
            bool premultiplied = false;   // 미리 곱한 알파로 덮어 그리기 (외곽선)
            bool screen = false;          // 스크린 합성: 결과 = 바탕 + 빛 × (1 - 바탕). 밝은 바탕 위에서는 빛이 덜 얹힌다 (빛줄기)
            bool mix = false;             // 지난 값과 섞기: 결과 = 새 값 × k + 지난 값 × (1 - k), k = OMSetBlendFactor (빛줄기 마스크)
            int depthBias = 0;
            float slopeBias = 0.0f;
        };

        auto make = [&](const PsoDesc& d)
        {
            auto vs = ReadFileBytes(shaderDir + d.vs + L".cso");
            std::vector<uint8_t> ps;
            if (d.ps) ps = ReadFileBytes(shaderDir + d.ps + L".cso");

            D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
            p.pRootSignature = m_rootSignature.Get();
            p.VS = { vs.data(), vs.size() };
            if (d.ps) p.PS = { ps.data(), ps.size() };

            for (auto& rt : p.BlendState.RenderTarget)
            {
                rt.BlendEnable = (d.additive || d.premultiplied || d.screen || d.mix) ? TRUE : FALSE;
                rt.SrcBlend = d.screen ? D3D12_BLEND_INV_DEST_COLOR : d.mix ? D3D12_BLEND_BLEND_FACTOR : D3D12_BLEND_ONE;
                rt.SrcBlendAlpha = d.screen ? D3D12_BLEND_ZERO : d.mix ? D3D12_BLEND_BLEND_FACTOR : D3D12_BLEND_ONE;
                rt.DestBlend = rt.DestBlendAlpha = d.mix ? D3D12_BLEND_INV_BLEND_FACTOR : (d.additive || d.screen) ? D3D12_BLEND_ONE
                                                 : d.premultiplied ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ZERO;
                rt.BlendOp = rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
                rt.LogicOp = D3D12_LOGIC_OP_NOOP;
                rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            }

            p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            p.RasterizerState.CullMode = d.cull;
            p.RasterizerState.FrontCounterClockwise = FALSE;
            p.RasterizerState.DepthBias = d.depthBias;
            p.RasterizerState.SlopeScaledDepthBias = d.slopeBias;
            p.RasterizerState.DepthClipEnable = TRUE;

            p.DepthStencilState.DepthEnable = d.depthTest ? TRUE : FALSE;
            p.DepthStencilState.DepthWriteMask = d.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
            p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

            p.SampleMask = UINT_MAX;
            p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            p.NumRenderTargets = d.rtvCount;
            for (UINT i = 0; i < p.NumRenderTargets; ++i) p.RTVFormats[i] = d.rtv[i];
            p.DSVFormat = d.dsv;
            p.SampleDesc.Count = 1;

            ComPtr<ID3D12PipelineState> pso;
            WITCH_CHECK(m_device->Native()->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)));
            return pso;
        };

        PsoDesc shadow{ L"Mesh_VSShadow", L"Mesh_PSShadow" };
        shadow.rtvCount = 0;
        shadow.slopeBias = 2.0f;
        shadow.depthBias = 200;

        m_psoMesh      = make({ L"Mesh_VSMesh", L"Mesh_PSMesh" });
        m_psoMeshSolid = make({ L"Mesh_VSMesh", L"Mesh_PSMeshSolid" });
        m_psoShadow    = make(shadow);

        m_psoTerrain   = make({ L"Terrain_VSTerrain", L"Terrain_PSTerrain" });
        PsoDesc tshadow = shadow;
        tshadow.vs = L"Terrain_VSTerrainShadow";
        tshadow.ps = L"Terrain_PSTerrainShadow";
        m_psoTerrainShadow = make(tshadow);
        m_psoSection   = make({ L"Terrain_VSSection", L"Terrain_PSSection" });
        m_psoWater     = make({ L"Terrain_VSWater", L"Terrain_PSWater" });

        auto post = [&](const wchar_t* ps, DXGI_FORMAT fmt, DXGI_FORMAT fmt2 = DXGI_FORMAT_UNKNOWN)
        {
            PsoDesc d{ L"Post_VSFullscreen", ps };
            d.rtv[0] = fmt;
            d.rtv[1] = fmt2;
            d.rtvCount = fmt2 == DXGI_FORMAT_UNKNOWN ? 1 : 2;
            d.dsv = DXGI_FORMAT_UNKNOWN;
            d.depthTest = d.depthWrite = false;
            return make(d);
        };
        if (m_rt) m_psoVisRT = post(L"Lighting_PSVisibilityRT", kVisFormat, kBleedFormat);
        m_psoVisRaster = post(L"Lighting_PSVisibilityRaster", kVisFormat, kBleedFormat);
        m_psoDenoise   = post(L"Lighting_PSDenoise", kVisFormat, kBleedFormat);
        m_psoResolve   = post(L"Lighting_PSResolve", kHdrFormat);
        {
            PsoDesc edge{ L"Post_VSFullscreen", L"Outline_PSEdge" };   // 외곽선: 툰 결과 위에 덮어 그림
            edge.rtv[0] = kHdrFormat;
            edge.rtvCount = 1;
            edge.dsv = DXGI_FORMAT_UNKNOWN;
            edge.depthTest = edge.depthWrite = false;
            edge.premultiplied = true;
            m_psoEdge = make(edge);
        }
        {
            PsoDesc shafts{ L"Post_VSFullscreen", L"Shafts_PSShafts" };   // 빛줄기: 합성된 화면(표시 공간) 위에 스크린으로 얹는다
            shafts.rtv[0] = kHdrFormat;
            shafts.rtvCount = 1;
            shafts.dsv = DXGI_FORMAT_UNKNOWN;
            shafts.depthTest = shafts.depthWrite = false;
            shafts.screen = true;
            m_psoShafts = make(shafts);
        }
        m_psoGapMap    = post(L"Lighting_PSGapMap", DXGI_FORMAT_R16_FLOAT);
        if (m_rt) m_psoGapMapRT = post(L"Lighting_PSGapMapRT", DXGI_FORMAT_R16_FLOAT);
        m_psoShaftBlur = post(L"Shafts_PSShaftBlur", DXGI_FORMAT_R16G16_FLOAT);
        {
            PsoDesc blend{ L"Post_VSFullscreen", L"Shafts_PSShaftShape" };   // 빛줄기의 모양: 지난 것과 섞어 쓴다
            blend.rtv[0] = DXGI_FORMAT_R16G16_FLOAT;
            blend.rtvCount = 1;
            blend.dsv = DXGI_FORMAT_UNKNOWN;
            blend.depthTest = blend.depthWrite = false;
            blend.mix = true;
            m_psoShaftBlend = make(blend);
        }
        m_psoComposite = post(L"Post_PSComposite", kHdrFormat);
        m_psoBright    = post(L"Post_PSBright", kHdrFormat);
        m_psoBlur      = post(L"Post_PSBlur", kHdrFormat);
        m_psoFinal     = post(L"Post_PSFinal", rhi::Device::kBackBufferRtvFormat);
    }

    void Renderer::MakeTarget(Target& t, DXGI_FORMAT format, uint32_t w, uint32_t h)
    {
        rhi::Device& d = *m_device;
        D3D12_CLEAR_VALUE cv{};
        cv.Format = format;     // 모두 0으로 지운다 (알파 0 = 배경)
        t.resource = d.CreateTexture2D(format, w, h, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv);
        t.rtv = d.AllocateRtv();
        d.Native()->CreateRenderTargetView(t.resource.Get(), nullptr, t.rtv);
        t.srv = d.CreateTextureSrv(t.resource.Get(), format);
        t.width = w;
        t.height = h;
    }

    void Renderer::FreeTarget(Target& t)
    {
        if (!t.resource) return;
        m_device->DeferRelease(std::move(t.resource));
        m_device->FreeRtv(t.rtv);
        m_device->FreeDescriptor(t.srv);
        t.resource.Reset();
    }

    void Renderer::CreateTargets()
    {
        rhi::Device& d = *m_device;
        MakeTarget(m_gAlbedo, kHdrFormat, m_width, m_height);
        MakeTarget(m_gNormal, kHdrFormat, m_width, m_height);
        MakeTarget(m_gMaterial, DXGI_FORMAT_R32_UINT, m_width, m_height);
        MakeTarget(m_visA, kVisFormat, m_width, m_height);
        MakeTarget(m_visB, kVisFormat, m_width, m_height);
        MakeTarget(m_bleedA, kBleedFormat, m_width, m_height);
        MakeTarget(m_bleedB, kBleedFormat, m_width, m_height);
        MakeTarget(m_hdr, kHdrFormat, m_width, m_height);
        MakeTarget(m_display, kHdrFormat, m_width, m_height);
        const uint32_t bw = std::max(1u, m_width / 4), bh = std::max(1u, m_height / 4);
        MakeTarget(m_bloomA, kHdrFormat, bw, bh);
        MakeTarget(m_bloomB, kHdrFormat, bw, bh);
        if (!m_gapMap.resource)
        {
            MakeTarget(m_gapMap, DXGI_FORMAT_R16_FLOAT, kGapMapSize, kGapMapSize);
            MakeTarget(m_shaftTmp, DXGI_FORMAT_R16G16_FLOAT, kGapMapSize, kGapMapSize);
            MakeTarget(m_shaftTmp2, DXGI_FORMAT_R16G16_FLOAT, kGapMapSize, kGapMapSize);
            MakeTarget(m_shaftMask, DXGI_FORMAT_R16G16_FLOAT, kGapMapSize, kGapMapSize);
        }

        D3D12_CLEAR_VALUE dc{};
        dc.Format = kDepthFormat;
        dc.DepthStencil.Depth = 1.0f;
        m_depth = d.CreateTexture2D(DXGI_FORMAT_R32_TYPELESS, m_width, m_height, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,
                                    D3D12_RESOURCE_STATE_DEPTH_WRITE, &dc);
        D3D12_DEPTH_STENCIL_VIEW_DESC dv{};
        dv.Format = kDepthFormat;
        dv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        m_depthDsv = d.AllocateDsv();
        d.Native()->CreateDepthStencilView(m_depth.Get(), &dv, m_depthDsv);
        m_depthSrv = d.CreateTextureSrv(m_depth.Get(), DXGI_FORMAT_R32_FLOAT);

        if (!m_shadow)
        {
            m_shadow = d.CreateTexture2D(DXGI_FORMAT_R32_TYPELESS, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE,
                                         D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &dc);
            m_shadowDsv = d.AllocateDsv();
            d.Native()->CreateDepthStencilView(m_shadow.Get(), &dv, m_shadowDsv);
            m_shadowSrv = d.CreateTextureSrv(m_shadow.Get(), DXGI_FORMAT_R32_FLOAT);
        }
    }

    void Renderer::ReleaseTargets()
    {
        if (!m_device)
            return;
        for (Target* t : { &m_gAlbedo, &m_gNormal, &m_gMaterial, &m_visA, &m_visB, &m_bleedA, &m_bleedB, &m_hdr, &m_display, &m_bloomA, &m_bloomB })
            FreeTarget(*t);
        if (m_depth)
        {
            m_device->DeferRelease(std::move(m_depth));
            m_device->FreeDsv(m_depthDsv);
            m_device->FreeDescriptor(m_depthSrv);
        }
        m_depth.Reset();
    }

    void Renderer::Resize(uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0 || (width == m_outWidth && height == m_outHeight))
            return;
        m_outWidth = width;
        m_outHeight = height;
        ApplyRenderSize();
    }

    // ────────────────────────────────────────────────────────────── 품질 단계 (목표 프레임 지키기)
    // 단계가 내려갈수록 가볍다. 내부 해상도를 낮추고, 낮은 단계에서는 AO 레이도 줄인다.
    // AO 레이는 가장 좋은 단계에서 설정값(RenderSettings.aoRays, 기본 4개) 그대로이고, 단계마다 그 비율만큼 쏜다 (4 · 4 · 3 · 2개).
    //   16 · 8 · 4개로 줄여 가던 앞의 세 단계는 하나로 합쳤다 (사용자 지시 2026-12-14: "4개로 내려").
    //   16개와 4개의 화면이 정지 화면에서도 움직이는 화면에서도 구분되지 않았다 (기술/그림자_AO.md §4).
    // 잰 값은 기술/프레임워크_보고서.md §6.
    namespace
    {
        struct QualityTier { float scale; float aoRays; };   // 내부 해상도 배율, AO 레이 수의 비율
        const QualityTier kQuality[] = { { 1.00f, 1.00f }, { 0.85f, 1.00f }, { 0.75f, 0.75f }, { 0.67f, 0.50f } };
        constexpr int kQualityCount = int(std::size(kQuality));

        // 그 단계에서 픽셀마다 쏘는 AO 레이 수 (설정값이 0이면 AO를 끈 것이므로 0 그대로)
        uint32_t TierAoRays(uint32_t rays, int level)
        {
            return rays == 0 ? 0u : std::max(1u, uint32_t(float(rays) * kQuality[level].aoRays + 0.5f));
        }
    }

    void Renderer::ApplyRenderSize()
    {
        const float scale = kQuality[m_quality].scale;
        const uint32_t w = std::max(64u, uint32_t(float(m_outWidth) * scale + 0.5f)), h = std::max(64u, uint32_t(float(m_outHeight) * scale + 0.5f));
        if (w == m_width && h == m_height)
            return;
        ReleaseTargets();
        m_width = w;
        m_height = h;
        CreateTargets();
    }

    void Renderer::UpdateQuality()
    {
        const double now = NowMs();
        const double dt = m_lastRenderMs > 0.0 ? now - m_lastRenderMs : 0.0;
        m_lastRenderMs = now;
        int level = m_quality;
        if (settings.qualityLevel >= 0)
            level = std::min(settings.qualityLevel, kQualityCount - 1);
        else if (settings.targetFrameMs > 0.0f && dt > 0.0 && dt < 250.0)   // 250ms 넘는 프레임(불러오기, 창 옮기기)은 세지 않는다
        {
            const double target = settings.targetFrameMs;
            if (m_settleFrames > 0)
            {
                --m_settleFrames;       // 시작 직후·단계를 바꾼 직후에는 프레임 시간이 튄다
                m_frameEma = dt;
            }
            else
            {
                m_frameEma += (dt - m_frameEma) * 0.1;
                m_overFrames = m_frameEma > target * 1.06 ? m_overFrames + 1 : 0;
                if (m_overFrames >= 20 && level < kQualityCount - 1)
                {
                    ++level;
                    if (now - m_lastRaiseMs < 30000.0)   // 올리자마자 다시 내려왔다 → 다음에는 더 오래 기다렸다가 올려 본다
                        m_raiseWaitMs = std::min(m_raiseWaitMs * 2.0, 1800000.0);
                }
                else if (level > 0 && m_frameEma <= target * 1.02 &&
                         now - m_lastQualityChangeMs > (m_frameEma < target * 0.75 ? 10000.0 : m_raiseWaitMs))
                {
                    --level;            // 여유가 뚜렷하면 10초 뒤, 아니면 한참 뒤에 한 칸 올려 본다
                    m_lastRaiseMs = now;
                }
            }
        }
        if (level != m_quality)
        {
            LogLine(L"[render] 품질 단계 %d → %d (평균 프레임 %.1f ms, 목표 %.1f ms) — AO 레이 %u개, 내부 해상도 %.0f%%",
                    m_quality, level, m_frameEma, settings.targetFrameMs, TierAoRays(settings.aoRays, level), kQuality[level].scale * 100.0f);
            m_quality = level;
            m_settleFrames = 60;
            m_overFrames = 0;
            m_lastQualityChangeMs = now;
        }
        ApplyRenderSize();
    }

    // ────────────────────────────────────────────────────────────── 등록

    uint32_t Renderer::AddMesh(const MeshData& data)
    {
        m_meshes.push_back(m_meshPool.Add(data));
        const uint32_t id = static_cast<uint32_t>(m_meshes.size() - 1);
        if (m_rt)
            m_rtScene.OnMeshAdded(id, m_meshes.back(), data);
        return id;
    }

    void Renderer::SetMeshWind(uint32_t mesh, const MeshWind& wind)
    {
        if (m_meshWind.size() <= mesh)
            m_meshWind.resize(size_t(mesh) + 1);
        m_meshWind[mesh] = wind;
    }

    uint32_t Renderer::FrameRows(const Instance& in, XMFLOAT4* out) const
    {
        if (m_wind.Active() && in.mesh < m_meshWind.size())
        {
            const MeshWind& w = m_meshWind[in.mesh];
            if (w.kind == MeshWind::Shear) { m_wind.ShearRows(in.rows, w.flex, out); return DRAW_SWAY; }
            if (w.kind == MeshWind::Branch) { m_wind.BranchRows(in.rows, w, out); return DRAW_REST_ORIGIN; }
        }
        memcpy(out, in.rows, INSTANCE_STRIDE);
        return 0;
    }

    uint32_t Renderer::AddTexture(const TextureData& data)
    {
        if (data.width == 0 || data.height == 0 || data.rgba.size() != size_t(data.width) * data.height * 4)
            throw std::runtime_error("AddTexture: bad texture data");
        // 밉 사슬을 1×1까지 만든다 (멀리서 잎맥·무늬가 자글거리지 않게)
        std::vector<TextureData> smaller;
        for (const TextureData* cur = &data; cur->width > 1 || cur->height > 1; cur = &smaller.back())
            smaller.push_back(Downsample(*cur));
        const DXGI_FORMAT format = data.srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
        const D3D12_RESOURCE_STATES read = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        TextureEntry e;
        e.resource = m_device->CreateTexture2D(format, data.width, data.height, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, static_cast<UINT16>(smaller.size() + 1));
        m_device->UploadTexture2D(e.resource.Get(), data.rgba.data(), data.width * 4, read, 0);
        for (size_t i = 0; i < smaller.size(); ++i)
            m_device->UploadTexture2D(e.resource.Get(), smaller[i].rgba.data(), smaller[i].width * 4, read, static_cast<UINT>(i + 1));
        e.srv = m_device->CreateTextureSrv(e.resource.Get(), format);
        e.average = AverageColorLinear(data);
        m_textures.push_back(std::move(e));
        return m_textures.back().srv + 1;   // 0은 "텍스처 없음"
    }

    void Renderer::SetBrushStrokes(const std::vector<TextureData>& strokes)
    {
        m_strokeCount = 0;
        if (strokes.empty())
            return;
        const uint32_t w = strokes[0].width, h = strokes[0].height;
        for (const TextureData& t : strokes)
            if (t.width != w || t.height != h || t.rgba.size() != size_t(w) * h * 4)
                throw std::runtime_error("SetBrushStrokes: strokes must share one size");
        UINT16 mips = 1;
        for (uint32_t s = std::max(w, h); s > 1; s >>= 1)
            ++mips;
        const D3D12_RESOURCE_STATES read = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        m_strokeTex = m_device->CreateTexture2D(DXGI_FORMAT_R8_UNORM, w, h, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST,
                                                nullptr, mips, static_cast<UINT16>(strokes.size()));
        std::vector<uint8_t> cur, next;
        for (size_t i = 0; i < strokes.size(); ++i)
        {
            cur.resize(size_t(w) * h);
            for (size_t p = 0; p < cur.size(); ++p)
                cur[p] = strokes[i].rgba[p * 4];
            uint32_t cw = w, ch = h;
            for (UINT16 mip = 0; mip < mips; ++mip)
            {
                // 배열 텍스처의 조각 번호 = 밉 + 장 × 밉 수
                m_device->UploadTexture2D(m_strokeTex.Get(), cur.data(), cw, read, static_cast<UINT>(i) * mips + mip);
                if (mip + 1 == mips)
                    break;
                const uint32_t nw = std::max(1u, cw / 2), nh = std::max(1u, ch / 2);   // 2×2 평균으로 절반
                next.resize(size_t(nw) * nh);
                for (uint32_t y = 0; y < nh; ++y)
                {
                    const uint32_t y0 = std::min(y * 2, ch - 1), y1 = std::min(y * 2 + 1, ch - 1);
                    for (uint32_t x = 0; x < nw; ++x)
                    {
                        const uint32_t x0 = std::min(x * 2, cw - 1), x1 = std::min(x * 2 + 1, cw - 1);
                        next[size_t(y) * nw + x] = static_cast<uint8_t>((cur[size_t(y0) * cw + x0] + cur[size_t(y0) * cw + x1] +
                                                                         cur[size_t(y1) * cw + x0] + cur[size_t(y1) * cw + x1] + 2) / 4);
                    }
                }
                cur.swap(next);
                cw = nw;
                ch = nh;
            }
        }
        m_strokeSrv = m_device->CreateTextureArraySrv(m_strokeTex.Get(), DXGI_FORMAT_R8_UNORM);
        m_strokeCount = static_cast<uint32_t>(strokes.size());
        LogLine(L"[render] 붓 자국 그림 %u장 (%ux%u, 밉 %u단)", m_strokeCount, w, h, unsigned(mips));
    }

    XMFLOAT3 Renderer::TextureAverage(uint32_t texture) const
    {
        for (const TextureEntry& e : m_textures)
            if (e.srv + 1 == texture)
                return e.average;
        return { 1, 1, 1 };
    }

    uint32_t Renderer::AddMaterial(const gpu::GpuMaterial& material)
    {
        if (m_materials.size() >= kMaxMaterials)
            throw std::runtime_error("Too many materials");
        const uint32_t id = static_cast<uint32_t>(m_materials.size());
        m_materials.push_back(material);
        m_device->UploadBuffer(m_materialBuffer.Get(), UINT64(id) * sizeof(gpu::GpuMaterial), &material,
                               sizeof(gpu::GpuMaterial),
                               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        return id;
    }

    namespace
    {
        // 용암빛이 닿는 정도: 용암 자리(액체 지도 b)를 넓게 흐려 알파에 넣는다. 용암 가장자리에서 1, 약 2.5m 밖에서 0.
        // (상자 흐림 세 번 = 가우스에 가깝다. 반지름은 약 1m.)
        void FillLavaGlow(std::vector<uint32_t>& liquid, uint32_t w, uint32_t h, float cellSize)
        {
            std::vector<float> a(liquid.size()), b(liquid.size());
            bool any = false;
            for (size_t i = 0; i < liquid.size(); ++i)
            {
                a[i] = ((liquid[i] >> 16) & 255u) > 127u ? 1.0f : 0.0f;
                any = any || a[i] > 0.0f;
                liquid[i] &= 0x00FFFFFFu;
            }
            if (!any)
                return;
            const int r = std::max(1, int(std::lround(1.0f / cellSize)));
            auto blur = [&](const std::vector<float>& src, std::vector<float>& dst, bool horizontal)
            {
                const int n = int(horizontal ? w : h), lines = int(horizontal ? h : w);
                const size_t step = horizontal ? 1 : w;
                for (int l = 0; l < lines; ++l)
                {
                    const size_t base = horizontal ? size_t(l) * w : size_t(l);
                    float sum = 0.0f;
                    for (int k = -r; k <= r; ++k) sum += src[base + size_t(std::clamp(k, 0, n - 1)) * step];
                    for (int i = 0; i < n; ++i)
                    {
                        dst[base + size_t(i) * step] = sum / float(2 * r + 1);
                        sum += src[base + size_t(std::min(i + r + 1, n - 1)) * step] - src[base + size_t(std::max(i - r, 0)) * step];
                    }
                }
            };
            for (int pass = 0; pass < 3; ++pass)
            {
                blur(a, b, true);
                blur(b, a, false);
            }
            for (size_t i = 0; i < liquid.size(); ++i)
                liquid[i] |= uint32_t(std::clamp(a[i] * 2.0f, 0.0f, 1.0f) * 255.0f + 0.5f) << 24;
        }
    }

    void Renderer::SetTerrain(const Heightfield& hf, float cubeHalfSize,
                              const std::vector<float>& waterLevel, const std::vector<uint32_t>& groundColor,
                              const std::vector<uint32_t>& liquid)
    {
        m_heightfield = &hf;
        if (m_rt)
            m_rtScene.InvalidateTerrain();   // 지형이 바뀌었다: 레이 트레이싱 쪽 지형도 다시 만든다
        const size_t texels = size_t(hf.Width()) * hf.Height();
        if (waterLevel.size() != texels || groundColor.size() != texels || (!liquid.empty() && liquid.size() != texels))
            throw std::runtime_error("SetTerrain: water/ground/liquid map size must match the heightmap");
        std::vector<uint32_t> liquidMap = liquid;
        if (liquidMap.empty())
            liquidMap.assign(texels, 0x00008080u);   // 멈춘 물
        FillLavaGlow(liquidMap, hf.Width(), hf.Height(), hf.CellSize());

        auto upload = [&](ComPtr<ID3D12Resource>& tex, uint32_t& srv, DXGI_FORMAT fmt, const void* data, UINT rowBytes)
        {
            if (tex)
            {
                m_device->DeferRelease(std::move(tex));
                m_device->FreeDescriptor(srv);
            }
            tex = m_device->CreateTexture2D(fmt, hf.Width(), hf.Height(), D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
            m_device->UploadTexture2D(tex.Get(), data, rowBytes,
                                      D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            srv = m_device->CreateTextureSrv(tex.Get(), fmt);
        };
        upload(m_heightTexture, m_heightSrv, DXGI_FORMAT_R32_FLOAT, hf.Data().data(), hf.Width() * sizeof(float));
        upload(m_waterTexture, m_waterSrv, DXGI_FORMAT_R32_FLOAT, waterLevel.data(), hf.Width() * sizeof(float));
        upload(m_groundTexture, m_groundSrv, DXGI_FORMAT_R8G8B8A8_UNORM, groundColor.data(), hf.Width() * sizeof(uint32_t));
        upload(m_liquidTexture, m_liquidSrv, DXGI_FORMAT_R8G8B8A8_UNORM, liquidMap.data(), hf.Width() * sizeof(uint32_t));

        // 지형 윗면 격자: 큐브 한 변 + 여유 1칸씩. 텍셀 격자에 맞춰 놓고 셰이더가 높이를 읽는다.
        const uint32_t cells = static_cast<uint32_t>(std::ceil(2.0f * cubeHalfSize / hf.CellSize())) + 2;
        const uint32_t n = cells + 1;
        std::vector<uint32_t> grid;
        grid.reserve(size_t(cells) * cells * 6);
        for (uint32_t j = 0; j < cells; ++j)
            for (uint32_t i = 0; i < cells; ++i)
            {
                const uint32_t v00 = j * n + i, v10 = v00 + 1, v01 = v00 + n, v11 = v01 + 1;
                grid.insert(grid.end(), { v00, v01, v11, v00, v11, v10 });   // 대각선 (0,0)-(1,1)
            }
        m_terrainGrid = m_meshPool.AddIndexOnly(grid);
        m_terrainGridSize = n;

        // 큐브 옆면 단면 벽: 셀마다 점 2개(셀 경계 + 대각선 교차점), 점마다 위·아래 정점.
        m_sectionPoints = cells * 2;
        std::vector<uint32_t> strip;
        for (uint32_t p = 0; p + 1 < m_sectionPoints; ++p)
        {
            const uint32_t t0 = p * 2, b0 = t0 + 1, t1 = t0 + 2, b1 = t0 + 3;
            strip.insert(strip.end(), { t0, b0, t1, t1, b0, b1 });
        }
        m_sectionStrip = m_meshPool.AddIndexOnly(strip);
        LogLine(L"[render] 지형 %ux%u (칸 %.3fm), 큐브 격자 %u×%u", hf.Width(), hf.Height(), hf.CellSize(), n, n);
    }

    // ────────────────────────────────────────────────────────────── 프레임

    void Renderer::BuildBatches(const SceneView& view)
    {
        m_visible.clear();
        m_batches.clear();
        m_wind.Update(settings.wind, view.time);

        XMFLOAT3 mn = view.cube->Min();
        XMFLOAT3 mx = view.cube->Max();
        mx.y = 1.0e4f;   // 윗면은 열려 있다
        if (view.world)
            view.world->Gather(mn, mx, m_visible);
        if (view.dynamicInstances)
            for (const Instance& in : *view.dynamicInstances)
                m_visible.push_back(&in);
        m_stats.visibleInstances = static_cast<uint32_t>(m_visible.size());

        // 큐브 밖이지만 큐브 안에 그림자를 드리울 수 있는 큰 물체 (숲: 해 쪽 이웃 나무들)
        m_casters.clear();
        m_casterBatches.clear();
        if (view.world)
        {
            // 큰 것만 훑는다 (격자가 따로 담아 둔다). 예전에는 둘레 12m 안의 풀 수만 포기까지 모은 뒤 크기로 걸렀다.
            constexpr float kReach = 12.0f;
            m_gatherTemp.clear();
            view.world->GatherLarge({ mn.x - kReach, mn.y - 2.0f, mn.z - kReach }, { mx.x + kReach, mx.y, mx.z + kReach }, m_gatherTemp);
            for (const Instance* in : m_gatherTemp)
            {
                const XMFLOAT3& c = in->boundsCenter;
                const float dx = std::max({ mn.x - c.x, 0.0f, c.x - mx.x }), dz = std::max({ mn.z - c.z, 0.0f, c.z - mx.z });
                const float dy = std::max({ mn.y - c.y, 0.0f, c.y - mx.y });
                if (dx * dx + dy * dy + dz * dz <= in->boundsRadius * in->boundsRadius) continue;   // 이미 큐브 안 목록에 있음
                m_casters.push_back(in);
            }
            if (!m_casters.empty())
            {
                std::sort(m_casters.begin(), m_casters.end(), [](const Instance* a, const Instance* b) { return a->mesh != b->mesh ? a->mesh < b->mesh : a->material < b->material; });
                auto t = m_device->AllocateTransient(UINT64(m_casters.size()) * INSTANCE_STRIDE, 16);
                m_casterRows.resize(m_casters.size() * 3);
                for (size_t i = 0; i < m_casters.size(); ++i)
                {
                    const Instance* in = m_casters[i];
                    FrameRows(*in, &m_casterRows[i * 3]);   // 큐브 밖 나무도 같은 바람에 움직인다 (그림자가 큐브 안으로 든다)
                    memcpy(t.cpu + i * INSTANCE_STRIDE, &m_casterRows[i * 3], INSTANCE_STRIDE);
                    if (m_casterBatches.empty() || m_casterBatches.back().mesh != in->mesh || m_casterBatches.back().material != in->material)
                    {
                        DrawBatch b{};
                        b.mesh = in->mesh;
                        b.material = in->material;
                        b.flags = m_materials[in->material].flags;
                        b.instanceByteOffset = static_cast<uint32_t>(t.offset + i * INSTANCE_STRIDE);
                        m_casterBatches.push_back(b);
                    }
                    ++m_casterBatches.back().instanceCount;
                }
            }
        }

        // 뼈대 캐릭터: 월드 행렬 1개 + 뼈 행렬들을 올리고, 부위마다 묶음 하나
        if (view.skinned)
            for (const SkinnedDraw& sd : *view.skinned)
            {
                if (!sd.parts || !sd.boneRows || sd.boneRows->empty()) continue;
                auto it = m_device->AllocateTransient(INSTANCE_STRIDE, 16);
                memcpy(it.cpu, sd.transform.rows, INSTANCE_STRIDE);
                const UINT64 boneBytes = UINT64(sd.boneRows->size()) * sizeof(XMFLOAT4);
                auto bt = m_device->AllocateTransient(boneBytes, 16);
                memcpy(bt.cpu, sd.boneRows->data(), size_t(boneBytes));
                for (const ModelPart& part : *sd.parts)
                {
                    DrawBatch b{};
                    b.mesh = part.mesh;
                    b.material = part.material;
                    b.flags = m_materials[part.material].flags | DRAW_SKINNED;
                    b.instanceByteOffset = static_cast<uint32_t>(it.offset);
                    b.instanceCount = 1;
                    b.bonesByteOffset = static_cast<uint32_t>(bt.offset);
                    m_batches.push_back(b);
                }
                ++m_stats.visibleInstances;
            }
        if (m_visible.empty())
            return;

        // 묶음 순서: 닫힌 고체 여부 → 메시 → 재질. 키는 인스턴스마다 한 번만 계산해 두고 정렬한다
        // (비교할 때마다 재질 표를 읽지 않게).
        m_sortKeys.resize(m_visible.size());
        for (size_t i = 0; i < m_visible.size(); ++i)
        {
            const Instance* in = m_visible[i];
            const uint64_t solid = (m_materials[in->material].flags & MATERIAL_SOLID) ? 1 : 0;
            m_sortKeys[i] = { (solid << 48) | (uint64_t(in->mesh) << 24) | uint64_t(in->material), in };
        }
        std::sort(m_sortKeys.begin(), m_sortKeys.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < m_visible.size(); ++i)
            m_visible[i] = m_sortKeys[i].second;

        // 이번 프레임의 행렬: 바람에 움직이는 식물은 여기서 움직인 행렬을 받는다. CPU 쪽 사본(m_visibleRows)은 레이 트레이싱 장면이 다시 쓴다
        // (업로드 영역은 읽기가 느린 메모리라 거기서 되읽지 않는다).
        auto t = m_device->AllocateTransient(UINT64(m_visible.size()) * INSTANCE_STRIDE, 16);
        // 서 있는 자세(바람이 불기 전)의 원점도 인스턴스마다 올린다. 바람에 도는 가지 묶음은 개체마다의 무늬 어긋남을 이 값으로 만든다 (Mesh.hlsl).
        // 이번 프레임 행렬의 원점은 돌면서 매 프레임 조금씩 바뀌어서, 그 값으로 난수를 뽑으면 껍질 얼룩과 잎 무늬가 프레임마다 통째로 바뀐다.
        static_assert(sizeof(XMFLOAT4) == ORIGIN_STRIDE, "서 있는 자세의 원점은 float4 하나");
        auto ot = m_device->AllocateTransient(UINT64(m_visible.size()) * ORIGIN_STRIDE, 16);
        m_visibleRows.resize(m_visible.size() * 3);
        m_restOrigins.resize(m_visible.size());
        for (size_t i = 0; i < m_visible.size(); ++i)
        {
            const Instance* in = m_visible[i];
            const uint32_t moved = FrameRows(*in, &m_visibleRows[i * 3]);
            m_restOrigins[i] = { in->rows[0].w, in->rows[1].w, in->rows[2].w, 0.0f };
            if (m_batches.empty() || (m_batches.back().flags & DRAW_SKINNED) || m_batches.back().mesh != in->mesh || m_batches.back().material != in->material)
            {
                DrawBatch b{};
                b.mesh = in->mesh;
                b.material = in->material;
                b.flags = m_materials[in->material].flags | moved;
                b.instanceByteOffset = static_cast<uint32_t>(t.offset + i * INSTANCE_STRIDE);
                b.instanceCount = 0;
                b.bonesByteOffset = 0;
                b.originByteOffset = static_cast<uint32_t>(ot.offset + i * ORIGIN_STRIDE);
                m_batches.push_back(b);
            }
            ++m_batches.back().instanceCount;
        }
        memcpy(t.cpu, m_visibleRows.data(), m_visible.size() * INSTANCE_STRIDE);
        memcpy(ot.cpu, m_restOrigins.data(), m_visible.size() * ORIGIN_STRIDE);
    }

    void Renderer::ComputeShadowMatrix(const SceneView& view, XMFLOAT4X4& out, float& texelWorld) const
    {
        // 큐브 상자(위는 그림자 높이까지)의 8 꼭짓점을 빛 공간에 넣어 딱 맞는 직교 범위를 잡는다.
        // 빛 공간 원점은 세계 원점에 고정 → 범위를 텍셀 단위로 맞추면 큐브가 움직여도 그림자 가장자리가 떨리지 않는다.
        const XMFLOAT3 mn = view.cube->Min(), mx = view.cube->Max();
        XMVECTOR dir = XMVector3Normalize(XMLoadFloat3(&view.lighting.lightDir));
        XMVECTOR up = std::fabs(XMVectorGetY(dir)) > 0.99f ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(0, 1, 0, 0);
        XMMATRIX lv = XMMatrixLookToLH(XMVectorZero(), dir, up);

        float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f, z0 = 1e30f, z1 = -1e30f;
        for (int c = 0; c < 8; ++c)
        {
            XMVECTOR p = XMVector3Transform(XMVectorSet(c & 1 ? mx.x : mn.x, c & 2 ? mx.y : mn.y, c & 4 ? mx.z : mn.z, 1), lv);
            x0 = std::min(x0, XMVectorGetX(p)); x1 = std::max(x1, XMVectorGetX(p));
            y0 = std::min(y0, XMVectorGetY(p)); y1 = std::max(y1, XMVectorGetY(p));
            z0 = std::min(z0, XMVectorGetZ(p)); z1 = std::max(z1, XMVectorGetZ(p));
        }
        // 정사각 텍셀: 긴 쪽 기준 크기, 텍셀 격자에 맞춰 범위를 늘림
        texelWorld = std::max(x1 - x0, y1 - y0) / float(SHADOW_MAP_SIZE - 2);
        auto snapDown = [&](float v) { return std::floor(v / texelWorld) * texelWorld; };
        x0 = snapDown(x0) - texelWorld; y0 = snapDown(y0) - texelWorld;
        x1 = x0 + texelWorld * SHADOW_MAP_SIZE; y1 = y0 + texelWorld * SHADOW_MAP_SIZE;
        // 해 쪽으로 40m 더: 큐브 밖 이웃 나무(그림자 투사체)도 그림자 맵에 들어오게
        XMMATRIX lp = XMMatrixOrthographicOffCenterLH(x0, x1, y0, y1, z0 - 40.0f, z1 + 1.0f);
        XMStoreFloat4x4(&out, lv * lp);
    }

    void Renderer::DrawBatches(ID3D12GraphicsCommandList* cl, bool shadowPass)
    {
        ID3D12PipelineState* current = nullptr;
        for (const DrawBatch& b : m_batches)
        {
            ID3D12PipelineState* pso = shadowPass ? m_psoShadow.Get()
                                     : (b.flags & MATERIAL_SOLID) ? m_psoMeshSolid.Get() : m_psoMesh.Get();
            if (pso != current) { cl->SetPipelineState(pso); current = pso; }
            const MeshHandle& m = m_meshes[b.mesh];
            gpu::DrawConstants dc{ m.vertexOffset, b.instanceByteOffset, b.material, b.flags, b.bonesByteOffset, 0, 0, b.originByteOffset };
            cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
            cl->DrawIndexedInstanced(m.indexCount, b.instanceCount, m.indexOffset, 0, 0);
            ++m_stats.drawCalls;
            if (!shadowPass) m_stats.triangles += uint64_t(m.indexCount / 3) * b.instanceCount;
        }
        if (shadowPass)
        {
            // 큐브 밖 그림자 투사체 (그림자 맵에만)
            for (const DrawBatch& b : m_casterBatches)
            {
                const MeshHandle& m = m_meshes[b.mesh];
                gpu::DrawConstants dc{ m.vertexOffset, b.instanceByteOffset, b.material, b.flags, 0, 0, 0, 0 };
                cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
                cl->DrawIndexedInstanced(m.indexCount, b.instanceCount, m.indexOffset, 0, 0);
                ++m_stats.drawCalls;
            }
            return;
        }

        // 외곽선은 여기서 그리지 않는다: 툰 결정 뒤 화면 패스 (Outline.hlsl)
    }

    void Renderer::DrawTerrain(ID3D12GraphicsCommandList* cl, bool shadowPass)
    {
        if (!m_heightfield)
            return;
        gpu::DrawConstants dc{};
        cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
        cl->SetPipelineState(shadowPass ? m_psoTerrainShadow.Get() : m_psoTerrain.Get());
        cl->DrawIndexedInstanced(m_terrainGrid.indexCount, 1, m_terrainGrid.indexOffset, 0, 0);
        ++m_stats.drawCalls;
        if (shadowPass)
            return;
        m_stats.triangles += m_terrainGrid.indexCount / 3;
        cl->SetPipelineState(m_psoSection.Get());
        cl->DrawIndexedInstanced(m_sectionStrip.indexCount, 4, m_sectionStrip.indexOffset, 0, 0);   // 옆면 4개
        ++m_stats.drawCalls;
        cl->SetPipelineState(m_psoWater.Get());
        cl->DrawIndexedInstanced(m_terrainGrid.indexCount, 1, m_terrainGrid.indexOffset, 0, 0);       // 수면
        ++m_stats.drawCalls;
    }

    void Renderer::FullscreenPass(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso, Target& dst,
                                  uint32_t source, uint32_t pass, Target* dst2, uint32_t source2)
    {
        // 상태 전환은 한 번에 묶어 보낸다 (타깃 2개짜리 패스도 호출 한 번)
        D3D12_RESOURCE_BARRIER bs[2];
        D3D12_CPU_DESCRIPTOR_HANDLE rtvs[2] = { dst.rtv, dst2 ? dst2->rtv : D3D12_CPU_DESCRIPTOR_HANDLE{} };
        const UINT n = dst2 ? 2u : 1u;
        bs[0] = dx::Transition(dst.resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        if (dst2)
            bs[1] = dx::Transition(dst2->resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cl->ResourceBarrier(n, bs);
        cl->OMSetRenderTargets(n, rtvs, FALSE, nullptr);
        SetViewport(cl, dst.width, dst.height);

        gpu::DrawConstants dc{};
        dc.materialId = source;
        dc.pass = pass;
        dc.source2 = source2;
        cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
        cl->SetPipelineState(pso);
        cl->DrawInstanced(3, 1, 0, 0);
        ++m_stats.drawCalls;

        for (UINT i = 0; i < n; ++i)
            std::swap(bs[i].Transition.StateBefore, bs[i].Transition.StateAfter);
        cl->ResourceBarrier(n, bs);
    }

    void Renderer::FillFrameConstants(FrameContext& f)
    {
        const SceneView& view = *f.view;
        const RenderSettings& s = settings;
        gpu::FrameConstants& fc = f.constants;

        const XMMATRIX proj = view.camera->Projection(m_device->AspectRatio());
        const XMMATRIX viewProj = view.camera->View() * proj;
        XMStoreFloat4x4(&fc.viewProj, viewProj);
        XMStoreFloat4x4(&fc.invViewProj, XMMatrixInverse(nullptr, viewProj));
        float shadowTexelWorld = 0.0f;
        ComputeShadowMatrix(view, fc.lightViewProj, shadowTexelWorld);

        // 조명
        const Lighting& L = view.lighting;
        fc.cameraPos = view.camera->Position();
        fc.time = view.time;
        XMStoreFloat3(&fc.sunDir, XMVector3Normalize(XMLoadFloat3(&L.lightDir)));
        fc.sunIntensity = L.lightIntensity;
        fc.litColor = L.litColor;
        fc.ambient = L.ambient;
        fc.shadeColor = L.shadeColor;
        fc.dayFactor = L.dayFactor;
        fc.skyTop = L.skyTop;
        fc.skyMid = L.skyMid;
        fc.skyBottom = L.skyBottom;
        fc.ambientSky = { L.ambientSky.x * s.ambientScale, L.ambientSky.y * s.ambientScale, L.ambientSky.z * s.ambientScale };
        fc.ambientGround = { L.ambientGround.x * s.ambientScale, L.ambientGround.y * s.ambientScale, L.ambientGround.z * s.ambientScale };
        fc.sunEnergy = s.sunEnergyOverride >= 0 ? s.sunEnergyOverride : L.sunEnergy;
        fc.vivid = s.vividOverride >= 0 ? s.vividOverride : L.vivid;

        // 큐브·그림자 맵
        fc.cubeMin = view.cube->Min();
        fc.cubeMax = view.cube->Max();
        fc.sectionDepth = view.cube->depth;
        fc.shadowNormalBias = shadowTexelWorld * 1.5f;
        fc.shadowTexel = 1.0f / SHADOW_MAP_SIZE;
        fc.frameIndex = m_device->FrameSlot();

        // 바인드리스 번호: 버퍼
        fc.vertexBufferIndex = m_meshPool.VertexSrv();
        fc.skinBufferIndex = m_meshPool.SkinSrv();
        fc.materialBufferIndex = m_materialSrv;
        fc.instanceBufferIndex = m_device->TransientSrv();
        fc.shadowMapIndex = m_shadowSrv;

        // 지형
        if (m_heightfield)
        {
            const float cell = m_heightfield->CellSize();
            const XMFLOAT2 org = m_heightfield->Origin();
            fc.heightmapIndex = m_heightSrv;
            fc.waterLevelIndex = m_waterSrv;
            fc.groundColorIndex = m_groundSrv;
            fc.liquidMapIndex = m_liquidSrv;
            fc.heightmapWidth = m_heightfield->Width();
            fc.heightmapHeight = m_heightfield->Height();
            fc.heightCellSize = cell;
            fc.heightOrigin = org;
            fc.terrainGridSize = m_terrainGridSize;
            fc.sectionPointCount = m_sectionPoints;
            fc.terrainGridOrigin = { org.x + (std::floor((fc.cubeMin.x - org.x) / cell) - 1.0f) * cell,
                                     org.y + (std::floor((fc.cubeMin.z - org.y) / cell) - 1.0f) * cell };
        }

        // 바인드리스 번호: 렌더 타깃
        fc.viewportSize = { float(m_width), float(m_height) };
        fc.hdrIndex = m_hdr.srv;
        fc.gAlbedoIndex = m_gAlbedo.srv;
        fc.gNormalIndex = m_gNormal.srv;
        fc.gMaterialIndex = m_gMaterial.srv;
        fc.depthIndex = m_depthSrv;
        fc.visIndex = m_visB.srv;          // 잡음 제거 마지막 결과
        fc.bleedIndex = m_bleedB.srv;      // 잡음 제거 마지막 결과
        fc.displayIndex = m_display.srv;
        fc.bloomIndex = m_bloomA.srv;
        fc.shaftMaskIndex = m_shaftMask.srv;
        fc.bloomSigma = 22.0f * (float(m_width) / 1600.0f) / 4.0f;   // post_s1: GaussianBlur(22) @1600px
        fc.bloomTexel = { 1.0f / float(m_bloomA.width), 1.0f / float(m_bloomA.height) };

        // 가시성
        f.rayTraced = m_rt && s.useRayTracing;
        fc.tlasIndex = m_rt ? m_rtScene.TlasSrv() : 0;
        fc.rayTracing = f.rayTraced ? 1u : 0u;
        fc.aoRays = TierAoRays(s.aoRays, m_quality);
        fc.groundMaterial = m_matGround;
        fc.sectionMaterial = m_matSection;
        fc.waterMaterial = m_matWater;

        // 조절값
        XMFLOAT4X4 p;
        XMStoreFloat4x4(&p, proj);
        fc.pixelScale = 2.0f / (p._22 * float(m_height));   // _22 = 1 / tan(fovY/2)
        fc.beamStrength = s.beamStrength * L.directLight;   // 직사광이 없으면 빛 기둥도 없다
        fc.outlineCrease = s.outlineCrease ? 1u : 0u;
        fc.bandT1 = s.bandT1;
        fc.bandT2Scale = s.bandT2Scale;
        fc.bandSoft1 = s.bandSoft1;
        fc.bandSoft2 = s.bandSoft2;
        fc.shadeDepth = s.shadeDepth;
        fc.shadeChroma = s.shadeChroma;
        fc.hueShiftScale = s.hueShiftScale;
        fc.bandTintScale = s.bandTintScale;
        fc.strokeStrength = s.strokeStrength;
        fc.edgeLight = s.edgeLight;
        fc.handLine = s.handLine;
        fc.skyPaint = s.skyPaint;
        fc.strokeTexIndex = m_strokeSrv;
        fc.strokeTexCount = m_strokeCount;
        fc.strokeTexture = m_strokeCount > 0 ? s.strokeTexture : 0.0f;
        fc.directLight = L.directLight;
        fc.starStrength = s.starStrength * L.starlight;
        fc.sunSoftTan = std::tan(XMConvertToRadians(s.sunSoftDeg));
        fc.bounceStrength = s.bounceStrength;
        fc.bleedStrength = s.bleedStrength;
        fc.lavaLight = m_heightfield ? s.lavaLight : 0.0f;
        fc.debugView = s.debugView;

        // 빛줄기의 틈 지도: 큐브 + 해 방향으로 기울어 들어오는 여유(4.5m). 세계 격자에 고정.
        LightShafts::Params& sp = f.shafts;
        {
            const float size = 2.0f * view.cube->halfSize + 9.0f;
            const float texel = size / kGapMapSize;
            fc.gapSize = size;
            fc.gapOrigin = { std::floor((view.cube->center.x - size * 0.5f) / texel) * texel,
                             std::floor((view.cube->center.y - size * 0.5f) / texel) * texel };
            fc.gapPlaneY = view.cube->groundY + 1.3f;   // 수관 아래: 잎을 다 지나온 햇살 무늬
            sp.origin = fc.gapOrigin;
            sp.size = size;
            sp.planeY = fc.gapPlaneY;
            sp.groundY = view.cube->groundY;
            sp.toSun = { -fc.sunDir.x, -fc.sunDir.y, -fc.sunDir.z };
        }
        // 수관 그늘 비율: 지난 요청 읽기 → 이번에 다시 잴지.
        ++m_frame;
        m_shafts.Poll(m_frame);
        // 이 값으로 숲 연출을 정하므로 빛줄기 세기와 상관없이 잰다 (해 1.5° / 큐브 1m마다)
        f.detectBeams = sp.toSun.y > 0.05f && m_shafts.WantDetection(sp);
    }

    // 1) 가시성 준비: 레이 트레이싱 장면(BLAS·TLAS) 또는 그림자 맵
    void Renderer::PassVisibilityInputs(ID3D12GraphicsCommandList* cl, FrameContext& f)
    {
        if (f.rayTraced)
        {
            ComPtr<ID3D12GraphicsCommandList4> cl4;
            WITCH_CHECK(cl->QueryInterface(IID_PPV_ARGS(&cl4)));
            RayTracingScene::TerrainInput ti;
            if (m_heightfield)
            {
                ti.heightfield = m_heightfield;
                ti.gridOrigin = f.constants.terrainGridOrigin;
                ti.gridSize = m_terrainGridSize;
                ti.gridIndices = m_terrainGrid;
            }
            m_rtInstances = m_visible;
            m_rtInstances.insert(m_rtInstances.end(), m_casters.begin(), m_casters.end());
            m_rtRows.assign(m_visibleRows.begin(), m_visibleRows.begin() + m_visible.size() * 3);
            m_rtRows.insert(m_rtRows.end(), m_casterRows.begin(), m_casterRows.begin() + m_casters.size() * 3);
            m_rtScene.Build(cl4.Get(), m_meshes, m_rtInstances, m_rtRows.data(), f.view->skinned, ti, m_materials);
        }
        // 그림자 맵: 대체 경로의 그림자와 틈 지도. 레이 트레이싱일 때는 그리지 않는다 (틈 지도도 레이로 만든다).
        if (!f.rayTraced)
        {
            auto b = dx::Transition(m_shadow.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
            cl->ResourceBarrier(1, &b);
            cl->OMSetRenderTargets(0, nullptr, FALSE, &m_shadowDsv);
            cl->ClearDepthStencilView(m_shadowDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
            SetViewport(cl, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE);
            DrawTerrain(cl, true);
            DrawBatches(cl, true);
            b = dx::Transition(m_shadow.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            cl->ResourceBarrier(1, &b);
        }
    }

    // 2) 본 패스 = G버퍼 (기본색·법선·재질). 끝나면 깊이 버퍼도 셰이더가 읽는 상태가 된다.
    void Renderer::PassGBuffer(ID3D12GraphicsCommandList* cl, FrameContext& f)
    {
        Target* g[3] = { &m_gAlbedo, &m_gNormal, &m_gMaterial };
        D3D12_RESOURCE_BARRIER bs[4];
        for (int i = 0; i < 3; ++i)
            bs[i] = dx::Transition(g[i]->resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cl->ResourceBarrier(3, bs);
        D3D12_CPU_DESCRIPTOR_HANDLE rtvs[3] = { m_gAlbedo.rtv, m_gNormal.rtv, m_gMaterial.rtv };
        cl->OMSetRenderTargets(3, rtvs, FALSE, &m_depthDsv);
        const float clear[4] = { 0, 0, 0, 0 };
        for (int i = 0; i < 3; ++i) cl->ClearRenderTargetView(rtvs[i], clear, 0, nullptr);
        cl->ClearDepthStencilView(m_depthDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        SetViewport(cl, m_width, m_height);
        DrawTerrain(cl, false);
        DrawBatches(cl, false);
        for (int i = 0; i < 3; ++i)
            std::swap(bs[i].Transition.StateBefore, bs[i].Transition.StateAfter);
        bs[3] = dx::Transition(m_depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cl->ResourceBarrier(4, bs);
        f.depthState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    }

    // 3) 가시성(그림자·AO) → 잡음 제거(3단 À-trous) → 툰 결정 → 외곽선
    void Renderer::PassLighting(ID3D12GraphicsCommandList* cl, FrameContext& f)
    {
        FullscreenPass(cl, f.rayTraced ? m_psoVisRT.Get() : m_psoVisRaster.Get(), m_visA, 0, 0, &m_bleedA);
        FullscreenPass(cl, m_psoDenoise.Get(), m_visB, m_visA.srv, 1, &m_bleedB, m_bleedA.srv);
        FullscreenPass(cl, m_psoDenoise.Get(), m_visA, m_visB.srv, 2, &m_bleedA, m_bleedB.srv);
        FullscreenPass(cl, m_psoDenoise.Get(), m_visB, m_visA.srv, 4, &m_bleedB, m_bleedA.srv);
        FullscreenPass(cl, m_psoResolve.Get(), m_hdr);
        FullscreenPass(cl, m_psoEdge.Get(), m_hdr);   // 외곽선: G버퍼에서 가장자리를 찾아 툰 결과 위에 긋는다
        // 빛줄기 마스크: 수관 아래 평면에서 해가 보이는 곳(틈 지도)을 만들고 두 가지 폭으로 흐린다 (Shafts.hlsl).
        // 매 프레임 만들되 지난 마스크와 섞어 천천히 따라가게 한다 (약 0.35초). 바람에 틈이 열리고 닫혀도 빛줄기가
        // 자글거리거나 계단으로 튀지 않고 느리게 숨 쉰다. (초당 12번만 갱신해 보니 밝기가 계단으로 바뀌는 것이 보였다.)
        const float shaftDt = f.view->time - m_shaftTime;
        if (m_shaftStep < 0 || shaftDt > 0.0f || f.detectBeams)
        {
            // 지난 마스크와 섞는 비율. 처음이거나 큐브가 멀리 옮겨졌으면(지도 자리가 달라졌다) 섞지 않는다.
            const XMFLOAT2 origin = f.constants.gapOrigin;
            const bool fresh = m_shaftStep < 0 || shaftDt > 1.0f || std::hypot(origin.x - m_shaftOrigin.x, origin.y - m_shaftOrigin.y) > 1.0f;
            m_shaftStep = 0;
            m_shaftTime = f.view->time;
            m_shaftOrigin = origin;
            FullscreenPass(cl, f.rayTraced ? m_psoGapMapRT.Get() : m_psoGapMap.Get(), m_gapMap);
            FullscreenPass(cl, m_psoShaftBlur.Get(), m_shaftTmp, m_gapMap.srv, 0);
            FullscreenPass(cl, m_psoShaftBlur.Get(), m_shaftTmp2, m_shaftTmp.srv, 1);
            const float k = fresh ? 1.0f : std::clamp(1.0f - std::exp(-std::max(shaftDt, 0.0f) / 0.35f), 0.0f, 1.0f), factor[4] = { k, k, k, k };
            cl->OMSetBlendFactor(factor);
            FullscreenPass(cl, m_psoShaftBlend.Get(), m_shaftMask, m_shaftTmp2.srv, 0);
            if (f.detectBeams)
                m_shafts.RequestReadback(cl, m_gapMap.resource.Get(), f.shafts, m_frame);
        }
    }

    // 숲의 빛줄기: 하늘까지 합성된 화면(표시 공간) 위에 스크린으로 얹는다 — 2D 합성에서 빛을 얹는 방식이다.
    // 어두운 숲 바닥 위에서는 그대로 밝아지고, 밝은 하늘 위에서는 거의 얹히지 않는다 (더하기로 얹으면 하늘이 하얗게 뜬다).
    // 픽셀마다 시선을 따라 빛줄기 마스크를 적분한다 (깊이 버퍼를 읽어 앞의 물체에서 멈춘다).
    void Renderer::PassShafts(ID3D12GraphicsCommandList* cl, FrameContext& f)
    {
        if (f.constants.beamStrength * f.constants.dayFactor <= 0.01f)   // 숲이 아니거나 밤이면 없다
            return;
        FullscreenPass(cl, m_psoShafts.Get(), m_display);
    }

    // 4) 합성 → 블룸 → 마무리 (백버퍼). 끝나면 깊이 버퍼를 다음 프레임의 쓰기 상태로 돌려놓는다.
    void Renderer::PassPost(ID3D12GraphicsCommandList* cl, FrameContext& f)
    {
        FullscreenPass(cl, m_psoComposite.Get(), m_display);
        PassShafts(cl, f);   // 블룸보다 먼저: 밝은 빛줄기는 블룸에 번진다
        FullscreenPass(cl, m_psoBright.Get(), m_bloomA);
        FullscreenPass(cl, m_psoBlur.Get(), m_bloomB, m_bloomA.srv, 0);
        FullscreenPass(cl, m_psoBlur.Get(), m_bloomA, m_bloomB.srv, 1);
        FullscreenPass(cl, m_psoBlur.Get(), m_bloomB, m_bloomA.srv, 0);   // 두 번 흐려 가우스 22px에 가깝게
        FullscreenPass(cl, m_psoBlur.Get(), m_bloomA, m_bloomB.srv, 1);   // 마지막 블룸은 bloomA에 있다

        auto b = dx::Transition(m_depth.Get(), f.depthState, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        cl->ResourceBarrier(1, &b);
        f.depthState = D3D12_RESOURCE_STATE_DEPTH_WRITE;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_device->BackBufferRtv();
        cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        SetViewport(cl, m_outWidth, m_outHeight);   // 마무리 패스만 화면 크기 (내부 해상도가 작으면 늘려 그린다)
        gpu::DrawConstants dc{};
        cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
        cl->SetPipelineState(m_psoFinal.Get());
        cl->DrawInstanced(3, 1, 0, 0);
        ++m_stats.drawCalls;
    }

    void Renderer::Render(ID3D12GraphicsCommandList* cl, const SceneView& view)
    {
        UpdateQuality();   // 목표 프레임에 맞춰 품질 단계를 고른다 (렌더 타깃을 다시 만들 수 있으므로 맨 먼저)
        const double t0 = NowMs();
        m_stats = {};
        m_stats.quality = m_quality;
        m_stats.renderWidth = m_width;
        m_stats.renderHeight = m_height;
        BuildBatches(view);
        m_stats.cpuBatchMs = float(NowMs() - t0);

        FrameContext f;
        f.view = &view;
        FillFrameConstants(f);
        auto cb = m_device->AllocateTransient(sizeof(f.constants), 256);
        memcpy(cb.cpu, &f.constants, sizeof(f.constants));

        cl->SetGraphicsRootSignature(m_rootSignature.Get());
        cl->SetGraphicsRootConstantBufferView(1, cb.gpu);
        D3D12_INDEX_BUFFER_VIEW ibv = m_meshPool.IndexView();
        cl->IASetIndexBuffer(&ibv);
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        PassVisibilityInputs(cl, f);
        PassGBuffer(cl, f);
        PassLighting(cl, f);
        PassPost(cl, f);
        m_stats.cpuRecordMs = float(NowMs() - t0);
    }
}
