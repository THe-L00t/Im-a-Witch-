#include "RayTracing.h"
#include "Renderer.h"
#include "../RHI/Device.h"

#include <algorithm>
#include <cstring>

using namespace DirectX;

namespace witch
{
    namespace
    {
        constexpr UINT64 Align(UINT64 v, UINT64 a) { return (v + a - 1) & ~(a - 1); }

        D3D12_RESOURCE_BARRIER UavBarrier()
        {
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            b.UAV.pResource = nullptr;   // 모든 UAV 접근 (가속 구조 빌드 순서 맞춤)
            return b;
        }
    }

    void RayTracingScene::Initialize(rhi::Device& device, const MeshPool& pool, uint32_t maxInstances)
    {
        m_device = &device;
        m_pool = &pool;
        m_maxInstances = maxInstances;

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
        in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
        in.NumDescs = maxInstances;
        in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        device.Native5()->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
        m_tlas = device.CreateBufferInState(Align(info.ResultDataMaxSizeInBytes, 256), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                            D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
        m_tlasScratch = device.CreateBufferInState(Align(info.ScratchDataSizeInBytes, 256), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                                   D3D12_RESOURCE_STATE_COMMON);   // 버퍼는 COMMON으로 만들어지고 빌드 때 UAV로 승격
        m_tlasSrv = device.CreateAccelerationStructureSrv(m_tlas->GetGPUVirtualAddress());
        LogLine(L"[rt] TLAS 인스턴스 최대 %u개 (%.1f MB)", maxInstances, double(info.ResultDataMaxSizeInBytes) / (1 << 20));
    }

    void RayTracingScene::OnMeshAdded(uint32_t meshId, const MeshHandle& handle, const MeshData& data)
    {
        if (m_blas.size() <= meshId) { m_blas.resize(meshId + 1); m_cpuSkin.resize(meshId + 1); }
        if (handle.indexCount == 0) return;
        if (!data.skin.empty())
        {
            auto cs = std::make_unique<CpuSkin>();
            cs->positions.reserve(data.vertices.size());
            for (const auto& v : data.vertices) cs->positions.push_back(v.position);
            cs->skin = data.skin;
            m_cpuSkin[meshId] = std::move(cs);
            return;   // 뼈대 메시는 매 프레임 스키닝해서 빌드
        }
        m_pending.push_back(meshId);
    }

    D3D12_RAYTRACING_GEOMETRY_DESC RayTracingScene::PoolGeometry(const MeshHandle& h) const
    {
        D3D12_RAYTRACING_GEOMETRY_DESC g{};
        g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        g.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        g.Triangles.VertexBuffer.StartAddress = m_pool->VertexAddress() + UINT64(h.vertexOffset) * sizeof(gpu::GpuVertex);
        g.Triangles.VertexBuffer.StrideInBytes = sizeof(gpu::GpuVertex);
        g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        g.Triangles.VertexCount = h.vertexCount;
        g.Triangles.IndexBuffer = m_pool->IndexAddress() + UINT64(h.indexOffset) * sizeof(uint32_t);
        g.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
        g.Triangles.IndexCount = h.indexCount;
        return g;
    }

    void RayTracingScene::BuildDynamic(ID3D12GraphicsCommandList4* cl, Dynamic& d, const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC>& geoms)
    {
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
        desc.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        desc.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
        desc.Inputs.NumDescs = UINT(geoms.size());
        desc.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        desc.Inputs.pGeometryDescs = geoms.data();
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        m_device->Native5()->GetRaytracingAccelerationStructurePrebuildInfo(&desc.Inputs, &info);
        if (info.ResultDataMaxSizeInBytes > d.resultSize)
        {
            if (d.result) m_device->DeferRelease(std::move(d.result));
            d.resultSize = Align(info.ResultDataMaxSizeInBytes, 256);
            d.result = m_device->CreateBufferInState(d.resultSize, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                                     D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
        }
        if (info.ScratchDataSizeInBytes > d.scratchSize)
        {
            if (d.scratch) m_device->DeferRelease(std::move(d.scratch));
            d.scratchSize = Align(info.ScratchDataSizeInBytes, 256);
            d.scratch = m_device->CreateBufferInState(d.scratchSize, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                                      D3D12_RESOURCE_STATE_COMMON);   // 버퍼는 COMMON으로 만들어지고 빌드 때 UAV로 승격
        }
        desc.DestAccelerationStructureData = d.result->GetGPUVirtualAddress();
        desc.ScratchAccelerationStructureData = d.scratch->GetGPUVirtualAddress();
        cl->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    }

    void RayTracingScene::Build(ID3D12GraphicsCommandList4* cl, const std::vector<MeshHandle>& meshes,
                                const std::vector<const Instance*>& instances, const XMFLOAT4* instanceRows, const std::vector<SkinnedDraw>* skinned,
                                const TerrainInput& terrain, const std::vector<gpu::GpuMaterial>& materials)
    {
        // 1) 새 메시 BLAS (한 번만)
        for (uint32_t id : m_pending)
        {
            const D3D12_RAYTRACING_GEOMETRY_DESC g = PoolGeometry(meshes[id]);
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
            desc.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
            desc.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
            desc.Inputs.NumDescs = 1;
            desc.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            desc.Inputs.pGeometryDescs = &g;
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
            m_device->Native5()->GetRaytracingAccelerationStructurePrebuildInfo(&desc.Inputs, &info);
            m_blas[id] = m_device->CreateBufferInState(Align(info.ResultDataMaxSizeInBytes, 256), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                                       D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
            ComPtr<ID3D12Resource> scratch = m_device->CreateBufferInState(Align(info.ScratchDataSizeInBytes, 256),
                                                                           D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                                                           D3D12_RESOURCE_STATE_COMMON);   // 버퍼는 COMMON으로 만들어지고 빌드 때 UAV로 승격
            desc.DestAccelerationStructureData = m_blas[id]->GetGPUVirtualAddress();
            desc.ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress();
            cl->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
            m_device->DeferRelease(std::move(scratch));
        }
        m_pending.clear();

        // 2) 지형 (큐브 격자 부분, 래스터와 같은 삼각형).
        //    격자가 지난번과 같으면 그 BLAS를 그대로 쓴다 — 큐브가 지형 한 칸(12.5cm)을 넘어갈 때만 다시 만든다.
        //    (예전에는 서 있을 때도 프레임마다 정점 4,489개를 채우고 BLAS를 새로 빌드했다.)
        bool haveTerrain = false;
        const bool terrainCached = m_terrain.result && m_terrainBuilt.heightfield == terrain.heightfield &&
                                   m_terrainBuilt.gridSize == terrain.gridSize &&
                                   m_terrainBuilt.gridOrigin.x == terrain.gridOrigin.x && m_terrainBuilt.gridOrigin.y == terrain.gridOrigin.y &&
                                   m_terrainBuilt.gridIndices.indexOffset == terrain.gridIndices.indexOffset;
        if (terrain.heightfield && terrain.gridSize > 1 && terrainCached)
            haveTerrain = true;
        else if (terrain.heightfield && terrain.gridSize > 1)
        {
            const Heightfield& hf = *terrain.heightfield;
            const uint32_t n = terrain.gridSize;
            auto t = m_device->AllocateTransient(UINT64(n) * n * sizeof(XMFLOAT3), 16);
            XMFLOAT3* pos = reinterpret_cast<XMFLOAT3*>(t.cpu);
            const float cell = hf.CellSize();
            const XMFLOAT2 org = hf.Origin();
            for (uint32_t j = 0; j < n; ++j)
                for (uint32_t i = 0; i < n; ++i)
                {
                    const float x = terrain.gridOrigin.x + i * cell, z = terrain.gridOrigin.y + j * cell;
                    const int tx = std::clamp(int(std::lround((x - org.x) / cell)), 0, int(hf.Width()) - 1);
                    const int tz = std::clamp(int(std::lround((z - org.y) / cell)), 0, int(hf.Height()) - 1);
                    pos[j * n + i] = { x, hf.At(uint32_t(tx), uint32_t(tz)), z };
                }
            D3D12_RAYTRACING_GEOMETRY_DESC g{};
            g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
            g.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
            g.Triangles.VertexBuffer.StartAddress = t.gpu;
            g.Triangles.VertexBuffer.StrideInBytes = sizeof(XMFLOAT3);
            g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
            g.Triangles.VertexCount = n * n;
            g.Triangles.IndexBuffer = m_pool->IndexAddress() + UINT64(terrain.gridIndices.indexOffset) * sizeof(uint32_t);
            g.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
            g.Triangles.IndexCount = terrain.gridIndices.indexCount;
            BuildDynamic(cl, m_terrain, { g });
            m_terrainBuilt = terrain;
            haveTerrain = true;
        }

        // 3) 뼈대 캐릭터 (CPU 스키닝 — Mesh.hlsl Skin()과 같은 식)
        size_t skinnedCount = 0;
        if (skinned)
        {
            if (m_skinned.size() < skinned->size()) m_skinned.resize(skinned->size());
            for (const SkinnedDraw& sd : *skinned)
            {
                if (!sd.parts || !sd.boneRows || sd.boneRows->empty()) { ++skinnedCount; continue; }
                const std::vector<XMFLOAT4>& rows = *sd.boneRows;
                std::vector<D3D12_RAYTRACING_GEOMETRY_DESC>& geoms = m_geomScratch;   // 프레임마다 새로 잡지 않는다
                geoms.clear();
                for (const ModelPart& part : *sd.parts)
                {
                    const CpuSkin* cs = part.mesh < m_cpuSkin.size() ? m_cpuSkin[part.mesh].get() : nullptr;
                    if (!cs) continue;
                    auto t = m_device->AllocateTransient(UINT64(cs->positions.size()) * sizeof(XMFLOAT3), 16);
                    XMFLOAT3* out = reinterpret_cast<XMFLOAT3*>(t.cpu);
                    for (size_t v = 0; v < cs->positions.size(); ++v)
                    {
                        const XMFLOAT3 p = cs->positions[v];
                        const XMUINT2 s = cs->skin[v];
                        XMFLOAT3 acc{ 0, 0, 0 };
                        for (int k = 0; k < 4; ++k)
                        {
                            const float w = float((s.y >> (8 * k)) & 255u) / 255.0f;
                            if (w <= 0) continue;
                            const uint32_t j = (s.x >> (8 * k)) & 255u;
                            const XMFLOAT4& r0 = rows[j * 3], &r1 = rows[j * 3 + 1], &r2 = rows[j * 3 + 2];
                            acc.x += (r0.x * p.x + r0.y * p.y + r0.z * p.z + r0.w) * w;
                            acc.y += (r1.x * p.x + r1.y * p.y + r1.z * p.z + r1.w) * w;
                            acc.z += (r2.x * p.x + r2.y * p.y + r2.z * p.z + r2.w) * w;
                        }
                        out[v] = acc;
                    }
                    D3D12_RAYTRACING_GEOMETRY_DESC g = PoolGeometry(meshes[part.mesh]);
                    g.Triangles.VertexBuffer.StartAddress = t.gpu;
                    g.Triangles.VertexBuffer.StrideInBytes = sizeof(XMFLOAT3);
                    geoms.push_back(g);
                }
                if (!geoms.empty()) BuildDynamic(cl, m_skinned[skinnedCount], geoms);
                ++skinnedCount;
            }
        }

        D3D12_RESOURCE_BARRIER uav = UavBarrier();
        cl->ResourceBarrier(1, &uav);

        // 4) TLAS: 큐브와 겹치는 인스턴스 + 지형 + 캐릭터
        const size_t maxN = std::min<size_t>(m_maxInstances, instances.size() + 1 + skinnedCount);
        auto t = m_device->AllocateTransient(UINT64(maxN) * sizeof(D3D12_RAYTRACING_INSTANCE_DESC), D3D12_RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT);
        auto* descs = reinterpret_cast<D3D12_RAYTRACING_INSTANCE_DESC*>(t.cpu);
        uint32_t count = 0;
        // id = InstanceID: 셰이더가 맞은 물체의 재질을 알 수 있게 재질 번호를 넣는다 (지형은 RT_TERRAIN_ID).
        // mask: 식물(얇은 재질)과 그 밖을 갈라 둔다 — 셰이더가 풀잎끼리의 그림자와 드리운 그림자를 따로 센다.
        auto push = [&](const XMFLOAT4 rows[3], D3D12_GPU_VIRTUAL_ADDRESS blas, uint32_t id, uint32_t mask)
        {
            if (count >= maxN || !blas) return;
            D3D12_RAYTRACING_INSTANCE_DESC& d = descs[count++];
            std::memset(&d, 0, sizeof(d));
            std::memcpy(d.Transform, rows, sizeof(float) * 12);   // 3x4 행 = Instance.rows 그대로
            d.InstanceID = id & 0xFFFFFF;
            d.InstanceMask = mask;
            d.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE | D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_OPAQUE;
            d.AccelerationStructure = blas;
        };
        for (size_t i = 0; i < instances.size(); ++i)
            if (const Instance* in = instances[i]; in->mesh < m_blas.size() && m_blas[in->mesh])
                push(instanceRows + i * 3, m_blas[in->mesh]->GetGPUVirtualAddress(), in->material,
                     in->material < materials.size() && (materials[in->material].flags & MATERIAL_THIN) ? RT_MASK_PLANT : RT_MASK_SOLID);
        if (haveTerrain)
        {
            const XMFLOAT4 identity[3] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };
            push(identity, m_terrain.result->GetGPUVirtualAddress(), RT_TERRAIN_ID, RT_MASK_SOLID);
        }
        if (skinned)
            for (size_t i = 0; i < skinned->size() && i < m_skinned.size(); ++i)
                if (m_skinned[i].result)
                    push((*skinned)[i].transform.rows, m_skinned[i].result->GetGPUVirtualAddress(),
                         (*skinned)[i].parts && !(*skinned)[i].parts->empty() ? (*skinned)[i].parts->front().material : 0u,   // 인물: 첫 부위의 재질
                         RT_MASK_SOLID);

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
        desc.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        desc.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
        desc.Inputs.NumDescs = count;
        desc.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        desc.Inputs.InstanceDescs = t.gpu;
        desc.DestAccelerationStructureData = m_tlas->GetGPUVirtualAddress();
        desc.ScratchAccelerationStructureData = m_tlasScratch->GetGPUVirtualAddress();
        cl->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
        cl->ResourceBarrier(1, &uav);
        m_lastInstances = count;
    }
}
