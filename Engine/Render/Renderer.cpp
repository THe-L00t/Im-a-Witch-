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
        constexpr DXGI_FORMAT kAoFormat = DXGI_FORMAT_R8_UNORM;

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

        CreateRootSignature();
        CreatePipelines(shaderDir);
        m_width = device.Width();
        m_height = device.Height();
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

        D3D12_STATIC_SAMPLER_DESC samplers[4]{};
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

        D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
        desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        desc.Desc_1_1.NumParameters = 2;
        desc.Desc_1_1.pParameters = params;
        desc.Desc_1_1.NumStaticSamplers = 4;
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
            DXGI_FORMAT rtv = kHdrFormat;
            UINT rtvCount = 2;          // 본 패스: 색 + 깊은 그늘색
            DXGI_FORMAT dsv = kDepthFormat;
            bool depthTest = true, depthWrite = true;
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
                rt.SrcBlend = rt.SrcBlendAlpha = D3D12_BLEND_ONE;
                rt.DestBlend = rt.DestBlendAlpha = D3D12_BLEND_ZERO;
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
            p.NumRenderTargets = d.rtv == DXGI_FORMAT_UNKNOWN ? 0 : d.rtvCount;
            for (UINT i = 0; i < p.NumRenderTargets; ++i) p.RTVFormats[i] = d.rtv;
            p.DSVFormat = d.dsv;
            p.SampleDesc.Count = 1;

            ComPtr<ID3D12PipelineState> pso;
            WITCH_CHECK(m_device->Native()->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)));
            return pso;
        };

        PsoDesc shadow{ L"Mesh_VSShadow", L"Mesh_PSShadow" };
        shadow.rtv = DXGI_FORMAT_UNKNOWN;
        shadow.slopeBias = 2.0f;
        shadow.depthBias = 200;

        m_psoMesh      = make({ L"Mesh_VSMesh", L"Mesh_PSMesh" });
        m_psoMeshSolid = make({ L"Mesh_VSMesh", L"Mesh_PSMeshSolid" });
        PsoDesc outline{ L"Mesh_VSOutline", L"Mesh_PSOutline" };
        outline.cull = D3D12_CULL_MODE_FRONT;
        m_psoOutline   = make(outline);
        m_psoShadow    = make(shadow);

        m_psoTerrain   = make({ L"Terrain_VSTerrain", L"Terrain_PSTerrain" });
        PsoDesc tshadow = shadow;
        tshadow.vs = L"Terrain_VSTerrainShadow";
        tshadow.ps = L"Terrain_PSTerrainShadow";
        m_psoTerrainShadow = make(tshadow);
        m_psoSection   = make({ L"Terrain_VSSection", L"Terrain_PSSection" });
        m_psoWater     = make({ L"Terrain_VSWater", L"Terrain_PSWater" });

        auto post = [&](const wchar_t* ps, DXGI_FORMAT fmt)
        {
            PsoDesc d{ L"Post_VSFullscreen", ps };
            d.rtv = fmt;
            d.rtvCount = 1;
            d.dsv = DXGI_FORMAT_UNKNOWN;
            d.depthTest = d.depthWrite = false;
            return make(d);
        };
        m_psoAO        = post(L"Post_PSAO", kAoFormat);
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
        MakeTarget(m_hdr, kHdrFormat, m_width, m_height);
        MakeTarget(m_deep, kHdrFormat, m_width, m_height);
        MakeTarget(m_ao, kAoFormat, m_width, m_height);
        MakeTarget(m_display, kHdrFormat, m_width, m_height);
        const uint32_t bw = std::max(1u, m_width / 4), bh = std::max(1u, m_height / 4);
        MakeTarget(m_bloomA, kHdrFormat, bw, bh);
        MakeTarget(m_bloomB, kHdrFormat, bw, bh);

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
        for (Target* t : { &m_hdr, &m_deep, &m_ao, &m_display, &m_bloomA, &m_bloomB })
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
        if (width == 0 || height == 0 || (width == m_width && height == m_height))
            return;
        ReleaseTargets();
        m_width = width;
        m_height = height;
        CreateTargets();
    }

    // ────────────────────────────────────────────────────────────── 등록

    uint32_t Renderer::AddMesh(const MeshData& data)
    {
        m_meshes.push_back(m_meshPool.Add(data));
        return static_cast<uint32_t>(m_meshes.size() - 1);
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

    void Renderer::SetTerrain(const Heightfield& hf, float cubeHalfSize,
                              const std::vector<float>& waterLevel, const std::vector<uint32_t>& groundColor)
    {
        m_heightfield = &hf;
        const size_t texels = size_t(hf.Width()) * hf.Height();
        if (waterLevel.size() != texels || groundColor.size() != texels)
            throw std::runtime_error("SetTerrain: water/ground map size must match the heightmap");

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

        XMFLOAT3 mn = view.cube->Min();
        XMFLOAT3 mx = view.cube->Max();
        mx.y = 1.0e4f;   // 윗면은 열려 있다
        if (view.world)
            view.world->Gather(mn, mx, m_visible);
        if (view.dynamicInstances)
            for (const Instance& in : *view.dynamicInstances)
                m_visible.push_back(&in);
        m_stats.visibleInstances = static_cast<uint32_t>(m_visible.size());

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

        auto key = [&](const Instance* in)
        {
            const uint64_t solid = (m_materials[in->material].flags & MATERIAL_SOLID) ? 1 : 0;
            return (solid << 48) | (uint64_t(in->mesh) << 24) | uint64_t(in->material);
        };
        std::sort(m_visible.begin(), m_visible.end(), [&](const Instance* a, const Instance* b) { return key(a) < key(b); });

        auto t = m_device->AllocateTransient(UINT64(m_visible.size()) * INSTANCE_STRIDE, 16);
        uint8_t* dst = t.cpu;
        for (size_t i = 0; i < m_visible.size(); ++i)
        {
            const Instance* in = m_visible[i];
            memcpy(dst + i * INSTANCE_STRIDE, in->rows, INSTANCE_STRIDE);
            if (m_batches.empty() || (m_batches.back().flags & DRAW_SKINNED) || m_batches.back().mesh != in->mesh || m_batches.back().material != in->material)
            {
                DrawBatch b{};
                b.mesh = in->mesh;
                b.material = in->material;
                b.flags = m_materials[in->material].flags;
                b.instanceByteOffset = static_cast<uint32_t>(t.offset + i * INSTANCE_STRIDE);
                b.instanceCount = 0;
                b.bonesByteOffset = 0;
                m_batches.push_back(b);
            }
            ++m_batches.back().instanceCount;
        }
    }

    void Renderer::ComputeShadowMatrix(const SceneView& view, XMFLOAT4X4& out, float& texelWorld) const
    {
        const XMFLOAT3 mn = view.cube->Min(), mx = view.cube->Max();
        XMVECTOR vmn = XMLoadFloat3(&mn), vmx = XMLoadFloat3(&mx);
        XMVECTOR center = (vmn + vmx) * 0.5f;
        const float radius = XMVectorGetX(XMVector3Length(vmx - vmn)) * 0.5f;

        XMVECTOR dir = XMVector3Normalize(XMLoadFloat3(&view.lighting.lightDir));
        XMVECTOR up = std::fabs(XMVectorGetY(dir)) > 0.99f ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(0, 1, 0, 0);
        XMMATRIX lv = XMMatrixLookAtLH(center - dir * (radius * 2.0f), center, up);
        XMMATRIX lp = XMMatrixOrthographicLH(radius * 2.0f, radius * 2.0f, 0.1f, radius * 4.0f);

        // 텍셀 단위로 고정: 큐브가 움직여도 그림자 가장자리가 떨리지 않게.
        const float half = SHADOW_MAP_SIZE * 0.5f;
        XMVECTOR o = XMVector3Transform(XMVectorZero(), lv * lp);
        const float ox = XMVectorGetX(o) * half, oy = XMVectorGetY(o) * half;
        lp.r[3] = XMVectorAdd(lp.r[3], XMVectorSet((std::round(ox) - ox) / half, (std::round(oy) - oy) / half, 0, 0));

        XMStoreFloat4x4(&out, lv * lp);
        texelWorld = radius * 2.0f / SHADOW_MAP_SIZE;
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
            gpu::DrawConstants dc{ m.vertexOffset, b.instanceByteOffset, b.material, b.flags, b.bonesByteOffset, 0, 0, 0 };
            cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
            cl->DrawIndexedInstanced(m.indexCount, b.instanceCount, m.indexOffset, 0, 0);
            ++m_stats.drawCalls;
            if (!shadowPass) m_stats.triangles += uint64_t(m.indexCount / 3) * b.instanceCount;
        }
        if (shadowPass)
            return;

        // 외곽선 (집·소품·인물만)
        bool set = false;
        for (const DrawBatch& b : m_batches)
        {
            if (!(b.flags & MATERIAL_OUTLINE))
                continue;
            if (!set) { cl->SetPipelineState(m_psoOutline.Get()); set = true; }
            const MeshHandle& m = m_meshes[b.mesh];
            gpu::DrawConstants dc{ m.vertexOffset, b.instanceByteOffset, b.material, b.flags, b.bonesByteOffset, 0, 0, 0 };
            cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
            cl->DrawIndexedInstanced(m.indexCount, b.instanceCount, m.indexOffset, 0, 0);
            ++m_stats.drawCalls;
        }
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
                                  uint32_t source, uint32_t pass)
    {
        auto b = dx::Transition(dst.resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cl->ResourceBarrier(1, &b);
        cl->OMSetRenderTargets(1, &dst.rtv, FALSE, nullptr);
        D3D12_VIEWPORT vp{ 0, 0, float(dst.width), float(dst.height), 0, 1 };
        D3D12_RECT sc{ 0, 0, LONG(dst.width), LONG(dst.height) };
        cl->RSSetViewports(1, &vp);
        cl->RSSetScissorRects(1, &sc);
        gpu::DrawConstants dc{};
        dc.materialId = source;
        dc.pass = pass;
        cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
        cl->SetPipelineState(pso);
        cl->DrawInstanced(3, 1, 0, 0);
        ++m_stats.drawCalls;
        b = dx::Transition(dst.resource.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cl->ResourceBarrier(1, &b);
    }

    void Renderer::Render(ID3D12GraphicsCommandList* cl, const SceneView& view)
    {
        m_stats = {};
        BuildBatches(view);

        // 프레임 상수
        gpu::FrameConstants fc{};
        XMMATRIX viewProj = view.camera->View() * view.camera->Projection(m_device->AspectRatio());
        XMStoreFloat4x4(&fc.viewProj, viewProj);
        XMStoreFloat4x4(&fc.invViewProj, XMMatrixInverse(nullptr, viewProj));
        float shadowTexelWorld = 0.0f;
        ComputeShadowMatrix(view, fc.lightViewProj, shadowTexelWorld);

        const Lighting& L = view.lighting;
        fc.cameraPos = view.camera->Position();
        fc.time = view.time;
        XMStoreFloat3(&fc.sunDir, XMVector3Normalize(XMLoadFloat3(&L.lightDir)));
        fc.sunIntensity = L.lightIntensity;
        fc.litColor = L.litColor;
        fc.ambient = L.ambient;
        fc.shadeColor = L.shadeColor;
        fc.dayFactor = L.dayFactor;
        fc.cubeMin = view.cube->Min();
        fc.cubeMax = view.cube->Max();
        fc.sectionDepth = view.cube->depth;
        fc.shadowNormalBias = shadowTexelWorld * 1.5f;
        fc.skyTop = L.skyTop;
        fc.skyMid = L.skyMid;
        fc.skyBottom = L.skyBottom;
        fc.shadowTexel = 1.0f / SHADOW_MAP_SIZE;
        fc.frameIndex = m_device->FrameSlot();
        fc.aoRadius = 0.35f;

        fc.vertexBufferIndex = m_meshPool.VertexSrv();
        fc.skinBufferIndex = m_meshPool.SkinSrv();
        fc.materialBufferIndex = m_materialSrv;
        fc.instanceBufferIndex = m_device->TransientSrv();
        fc.shadowMapIndex = m_shadowSrv;

        if (m_heightfield)
        {
            const float cell = m_heightfield->CellSize();
            const XMFLOAT2 org = m_heightfield->Origin();
            fc.heightmapIndex = m_heightSrv;
            fc.waterLevelIndex = m_waterSrv;
            fc.groundColorIndex = m_groundSrv;
            fc.heightmapWidth = m_heightfield->Width();
            fc.heightmapHeight = m_heightfield->Height();
            fc.heightCellSize = cell;
            fc.heightOrigin = org;
            fc.terrainGridSize = m_terrainGridSize;
            fc.sectionPointCount = m_sectionPoints;
            fc.terrainGridOrigin = { org.x + (std::floor((fc.cubeMin.x - org.x) / cell) - 1.0f) * cell,
                                     org.y + (std::floor((fc.cubeMin.z - org.y) / cell) - 1.0f) * cell };
        }
        fc.viewportSize = { float(m_width), float(m_height) };
        fc.hdrIndex = m_hdr.srv;
        fc.deepIndex = m_deep.srv;
        fc.depthIndex = m_depthSrv;
        fc.aoIndex = m_ao.srv;
        fc.displayIndex = m_display.srv;
        fc.bloomIndex = m_bloomA.srv;
        fc.bloomSigma = 22.0f * (float(m_width) / 1600.0f) / 4.0f;   // post_s1: GaussianBlur(22) @1600px
        fc.bloomTexel = { 1.0f / float(m_bloomA.width), 1.0f / float(m_bloomA.height) };
        fc.debugView = debugView;

        auto cb = m_device->AllocateTransient(sizeof(fc), 256);
        memcpy(cb.cpu, &fc, sizeof(fc));

        cl->SetGraphicsRootSignature(m_rootSignature.Get());
        cl->SetGraphicsRootConstantBufferView(1, cb.gpu);
        D3D12_INDEX_BUFFER_VIEW ibv = m_meshPool.IndexView();
        cl->IASetIndexBuffer(&ibv);
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        // 1) 그림자
        {
            auto b = dx::Transition(m_shadow.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
            cl->ResourceBarrier(1, &b);
            cl->OMSetRenderTargets(0, nullptr, FALSE, &m_shadowDsv);
            cl->ClearDepthStencilView(m_shadowDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
            D3D12_VIEWPORT vp{ 0, 0, float(SHADOW_MAP_SIZE), float(SHADOW_MAP_SIZE), 0, 1 };
            D3D12_RECT sc{ 0, 0, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE };
            cl->RSSetViewports(1, &vp);
            cl->RSSetScissorRects(1, &sc);
            DrawTerrain(cl, true);
            DrawBatches(cl, true);
            b = dx::Transition(m_shadow.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            cl->ResourceBarrier(1, &b);
        }

        // 2) 본 패스: 색 + 깊은 그늘색
        {
            D3D12_RESOURCE_BARRIER bs[2] = {
                dx::Transition(m_hdr.resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
                dx::Transition(m_deep.resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET) };
            cl->ResourceBarrier(2, bs);
            D3D12_CPU_DESCRIPTOR_HANDLE rtvs[2] = { m_hdr.rtv, m_deep.rtv };
            cl->OMSetRenderTargets(2, rtvs, FALSE, &m_depthDsv);
            const float clear[4] = { 0, 0, 0, 0 };
            cl->ClearRenderTargetView(m_hdr.rtv, clear, 0, nullptr);
            cl->ClearRenderTargetView(m_deep.rtv, clear, 0, nullptr);
            cl->ClearDepthStencilView(m_depthDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
            D3D12_VIEWPORT vp{ 0, 0, float(m_width), float(m_height), 0, 1 };
            D3D12_RECT sc{ 0, 0, LONG(m_width), LONG(m_height) };
            cl->RSSetViewports(1, &vp);
            cl->RSSetScissorRects(1, &sc);
            DrawTerrain(cl, false);
            DrawBatches(cl, false);
            D3D12_RESOURCE_BARRIER be[3] = {
                dx::Transition(m_hdr.resource.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
                dx::Transition(m_deep.resource.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
                dx::Transition(m_depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) };
            cl->ResourceBarrier(3, be);
        }

        // 3) AO → 합성 → 블룸 → 마무리
        FullscreenPass(cl, m_psoAO.Get(), m_ao);
        FullscreenPass(cl, m_psoComposite.Get(), m_display);
        FullscreenPass(cl, m_psoBright.Get(), m_bloomA);
        FullscreenPass(cl, m_psoBlur.Get(), m_bloomB, m_bloomA.srv, 0);
        FullscreenPass(cl, m_psoBlur.Get(), m_bloomA, m_bloomB.srv, 1);
        FullscreenPass(cl, m_psoBlur.Get(), m_bloomB, m_bloomA.srv, 0);   // 두 번 흐려 가우스 22px에 가깝게
        FullscreenPass(cl, m_psoBlur.Get(), m_bloomA, m_bloomB.srv, 1);
        {
            // 마지막 블룸은 bloomA에 있다
            auto b = dx::Transition(m_depth.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
            cl->ResourceBarrier(1, &b);
            D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_device->BackBufferRtv();
            cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
            D3D12_VIEWPORT vp{ 0, 0, float(m_width), float(m_height), 0, 1 };
            D3D12_RECT sc{ 0, 0, LONG(m_width), LONG(m_height) };
            cl->RSSetViewports(1, &vp);
            cl->RSSetScissorRects(1, &sc);
            gpu::DrawConstants dc{};
            cl->SetGraphicsRoot32BitConstants(0, sizeof(dc) / 4, &dc, 0);
            cl->SetPipelineState(m_psoFinal.Get());
            cl->DrawInstanced(3, 1, 0, 0);
            ++m_stats.drawCalls;
        }
    }
}
