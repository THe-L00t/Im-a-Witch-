// InstanceGrid.h — 세계에 놓인 정적 인스턴스(식물·건물·소품)를 격자 칸으로 나눠 둔다.
//
// 디오라마 큐브는 작으므로(8m), 매 프레임 큐브와 겹치는 칸만 훑으면 된다.
// 맵 전체에 수십만 개가 있어도 한 프레임에 보는 것은 큐브 주변 몇 칸뿐이다.
#pragma once

#include "../Core/Common.h"

namespace witch
{
    struct MeshHandle;

    struct Instance
    {
        DirectX::XMFLOAT4 rows[3];      // 3x4 월드 행렬 (Shared.hlsli의 INSTANCE_STRIDE와 같은 배치)
        DirectX::XMFLOAT3 boundsCenter; // 월드 경계 구
        float             boundsRadius;
        uint32_t          mesh;
        uint32_t          material;

        static Instance Make(DirectX::FXMMATRIX world, uint32_t mesh, uint32_t material, const MeshHandle& handle);
    };

    class InstanceGrid
    {
    public:
        void Create(DirectX::XMFLOAT2 origin, DirectX::XMFLOAT2 size, float cellSize);
        void Add(const Instance& inst);
        size_t Count() const { return m_instances.size(); }

        // 경계 구가 상자(min~max)와 겹치는 인스턴스를 out에 붙인다.
        void Gather(const DirectX::XMFLOAT3& mn, const DirectX::XMFLOAT3& mx, std::vector<const Instance*>& out) const;

    private:
        DirectX::XMFLOAT2 m_origin{ 0, 0 };
        float    m_cellSize = 8.0f;
        int      m_cellsX = 0, m_cellsZ = 0;
        float    m_maxRadius = 0.0f;
        std::vector<Instance> m_instances;
        std::vector<std::vector<uint32_t>> m_cells;
    };
}
