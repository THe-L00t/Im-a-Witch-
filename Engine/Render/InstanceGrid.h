// InstanceGrid.h — 세계에 놓인 정적 인스턴스(식물·건물·소품)를 격자 칸으로 나눠 둔다.
//
// 디오라마 큐브는 작으므로(한 변 18.8m, Diorama.h), 매 프레임 큐브와 겹치는 칸만 훑으면 된다.
// 맵 전체에 수십만 개가 있어도 한 프레임에 보는 것은 큐브 주변 몇 칸뿐이다.
//
// 칸에는 중심만 넣으므로 찾을 때 "가장 큰 반지름"만큼 범위를 넓혀야 한다. 나무 한 그루(반지름 몇 m) 때문에
// 풀 수만 포기를 더 훑지 않도록, 작은 것과 큰 것을 따로 담는다 (kLargeRadius 기준):
//   작은 것 = 풀·꽃·돌처럼 수가 많다 → 조금만 넓혀 훑는다.
//   큰 것   = 나무·집처럼 수가 적다 → 넓게 훑어도 싸다. 큐브 밖 그림자 투사체도 여기서만 찾는다.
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

        static constexpr float kLargeRadius = 0.8f;   // 이 반지름부터 "큰 것" (큐브 밖에서도 그림자를 드리울 만한 크기)

        // 경계 구가 상자(min~max)와 겹치는 인스턴스를 out에 붙인다.
        void Gather(const DirectX::XMFLOAT3& mn, const DirectX::XMFLOAT3& mx, std::vector<const Instance*>& out) const;
        // 같은 조건에서 큰 것만 (반지름 kLargeRadius 이상).
        void GatherLarge(const DirectX::XMFLOAT3& mn, const DirectX::XMFLOAT3& mx, std::vector<const Instance*>& out) const;

    private:
        struct Tier   // 크기 등급 하나: 칸마다 인스턴스 번호, 그 등급에서 가장 큰 반지름
        {
            std::vector<std::vector<uint32_t>> cells;
            float maxRadius = 0.0f;
        };
        void GatherTier(const Tier& tier, const DirectX::XMFLOAT3& mn, const DirectX::XMFLOAT3& mx, std::vector<const Instance*>& out) const;

        DirectX::XMFLOAT2 m_origin{ 0, 0 };
        float    m_cellSize = 8.0f;
        int      m_cellsX = 0, m_cellsZ = 0;
        std::vector<Instance> m_instances;
        Tier     m_small, m_large;
    };
}
