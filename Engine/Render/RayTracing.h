// RayTracing.h — 그림자·AO 계산용 레이 트레이싱 장면 (DXR 1.1 인라인 RayQuery).
//
//  - 메시마다 BLAS 하나 (등록 뒤 첫 프레임에 빌드, 이후 그대로). 모두 불투명 — 빌보드·알파 컷아웃이 없는 게임이라 가능.
//  - 매 프레임: 큐브와 겹치는 인스턴스(수천 개)로 TLAS를 새로 빌드. 큐브 밖 것은 넣지 않는다.
//  - 지형: 큐브 격자 부분만 CPU로 정점을 만들어 BLAS (래스터 지형과 같은 삼각형). 큐브가 지형 칸을 넘어갈 때만 다시 만든다.
//  - 뼈대 캐릭터: CPU에서 같은 식으로 스키닝해 매 프레임 BLAS.
#pragma once

#include "../Core/Common.h"
#include "Mesh.h"
#include "InstanceGrid.h"
#include "Heightfield.h"

namespace witch
{
    namespace rhi { class Device; }
    namespace gpu { struct GpuMaterial; }
    struct SkinnedDraw;

    class RayTracingScene
    {
    public:
        struct TerrainInput
        {
            const Heightfield* heightfield = nullptr;
            DirectX::XMFLOAT2  gridOrigin{ 0, 0 };
            uint32_t           gridSize = 0;    // 한 변 정점 수
            MeshHandle         gridIndices{};   // 메시 풀의 격자 인덱스
        };

        void Initialize(rhi::Device& device, const MeshPool& pool, uint32_t maxInstances = 65536);
        void OnMeshAdded(uint32_t meshId, const MeshHandle& handle, const MeshData& data);

        // 지형 높이가 바뀌면 부른다 (다음 Build에서 지형 BLAS를 다시 만든다).
        void InvalidateTerrain() { m_terrainBuilt = {}; }

        // 명령 목록에 BLAS(새 메시·지형·캐릭터)와 TLAS 빌드를 기록한다. 끝에 UAV 장벽 포함.
        // materials: 인스턴스 마스크(식물 / 그 밖)를 정하는 데 쓴다.
        // instanceRows: 인스턴스마다 3행씩, 이번 프레임의 행렬 (바람에 움직인 식물은 Instance.rows와 다르다 — 화면에 그린 것과 같은 행렬이어야 한다).
        void Build(ID3D12GraphicsCommandList4* cl, const std::vector<MeshHandle>& meshes,
                   const std::vector<const Instance*>& instances, const DirectX::XMFLOAT4* instanceRows, const std::vector<SkinnedDraw>* skinned,
                   const TerrainInput& terrain, const std::vector<gpu::GpuMaterial>& materials);

        uint32_t TlasSrv() const { return m_tlasSrv; }
        uint32_t LastInstanceCount() const { return m_lastInstances; }

    private:
        struct Dynamic   // 다시 빌드할 수 있는 BLAS (지형, 뼈대 캐릭터)
        {
            ComPtr<ID3D12Resource> result, scratch;
            UINT64 resultSize = 0, scratchSize = 0;
        };
        struct CpuSkin
        {
            std::vector<DirectX::XMFLOAT3> positions;
            std::vector<DirectX::XMUINT2>  skin;
        };

        D3D12_RAYTRACING_GEOMETRY_DESC PoolGeometry(const MeshHandle& h) const;
        void BuildDynamic(ID3D12GraphicsCommandList4* cl, Dynamic& d, const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC>& geoms);

        rhi::Device*      m_device = nullptr;
        const MeshPool*   m_pool = nullptr;
        std::vector<ComPtr<ID3D12Resource>> m_blas;        // 메시 번호별 (빌드 전 = 비어 있음)
        std::vector<uint32_t>               m_pending;     // 빌드할 메시
        std::vector<std::unique_ptr<CpuSkin>> m_cpuSkin;   // 메시 번호별 (뼈대 메시만)

        Dynamic                 m_terrain;
        TerrainInput            m_terrainBuilt;   // m_terrain을 만들 때의 입력 (같으면 다시 만들지 않는다)
        std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> m_geomScratch;
        std::vector<Dynamic>    m_skinned;

        ComPtr<ID3D12Resource>  m_tlas, m_tlasScratch;
        uint32_t                m_tlasSrv = 0xFFFFFFFF;
        uint32_t                m_maxInstances = 0;
        uint32_t                m_lastInstances = 0;
    };
}
