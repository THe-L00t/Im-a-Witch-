// Mesh.h — CPU 메시 데이터, 절차 생성 도우미, GPU 메시 풀.
//
// 메시 풀: 모든 메시의 정점·인덱스를 큰 버퍼 하나씩에 모아 둔다.
//  - 정점은 셰이더가 바인드리스 StructuredBuffer에서 직접 읽는다 (입력 레이아웃 없음).
//  - 인덱스는 메시 안 로컬 번호. 그리기 때 vertexOffset을 루트 상수로 넘긴다.
//  → 그리기마다 정점 버퍼를 바꾸지 않아 식물 종이 많아도 상태 변경이 적다.
#pragma once

#include "../Core/Common.h"
#include "../../Shaders/Shared.hlsli"

namespace witch
{
    namespace rhi { class Device; }

    uint32_t PackColor(const DirectX::XMFLOAT3& linear, float alpha = 1.0f);
    DirectX::XMFLOAT3 SrgbToLinear(uint32_t rgbHex);

    // 붓·결 방향 (GpuVertex.flow). 붓 자국과 나무결이 이 방향으로 길쭉해진다 — 널·보·기둥은 길이 방향, 팔다리는 뻗은 방향.
    // 길이가 0인 벡터는 0(방향 없음)이 된다: 그런 정점은 "면 위에서 위쪽"으로 칠해진다 (벽은 위아래, 지붕은 경사).
    uint32_t PackFlow(const DirectX::XMFLOAT3& direction);
    DirectX::XMFLOAT3 UnpackFlow(uint32_t packed);

    // 스킨 정점: x = 뼈 번호 4개(8비트씩), y = 가중치 4개(8비트 정규화, 합 255)
    DirectX::XMUINT2 PackSkin(const uint32_t joints[4], const float weights[4]);
    inline DirectX::XMUINT2 RigidSkin(uint32_t joint) { return { joint, 255u }; }

    struct MeshData
    {
        std::vector<gpu::GpuVertex> vertices;
        std::vector<uint32_t>       indices;
        std::vector<DirectX::XMUINT2> skin;     // 비었으면 뼈대 없음. 있으면 정점 수와 같다.

        void Append(const MeshData& other);
        void SetRigid(uint32_t joint);          // 모든 정점을 뼈 하나에 붙임
        void Transform(DirectX::FXMMATRIX m);   // 균일 배율 가정 (법선·붓 방향은 회전만)
        void SetFlow(const DirectX::XMFLOAT3& direction);   // 모든 정점에 같은 붓·결 방향 (0 벡터 = 지움)
        void ComputeBounds(DirectX::XMFLOAT3& center, float& radius) const;
    };

    // 삼각형을 만들 때 바깥쪽 방향을 주면 앞면(시계 방향, 왼손 좌표계)이 그쪽을 보도록 정렬한다.
    // 고체 단면 채움은 앞면/뒷면 구분에 의존하므로 고체 메시는 반드시 이 규칙을 지킨다.
    class MeshBuilder
    {
    public:
        uint32_t AddVertex(const DirectX::XMFLOAT3& p, const DirectX::XMFLOAT3& n,
                           const DirectX::XMFLOAT2& uv, uint32_t color, uint32_t flow = 0);
        void AddTriangle(uint32_t a, uint32_t b, uint32_t c, const DirectX::XMFLOAT3& outward);
        MeshData& Data() { return m_data; }
        MeshData  Take() { return std::move(m_data); }

    private:
        MeshData m_data;
    };

    namespace Shapes
    {
        // 길쭉한 상자(가장 긴 변이 둘째 변의 2.5배 이상 — 널·보·기둥)는 긴 변 방향을 붓·결 방향으로 가진다.
        MeshData Box(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& halfExtents, uint32_t color);
        // +Y 방향 원뿔대. 아래 반지름 r0, 위 반지름 r1 (0이면 원뿔). 뚜껑 포함(닫힌 고체).
        MeshData Frustum(float r0, float r1, float height, int segments, uint32_t color);
        // 맞배지붕 삼각기둥: x 방향 길이 2*hx, 밑변 폭 2*hz, 높이 h. 밑면 y=0.
        MeshData Gable(float hx, float hz, float h, uint32_t color);
        // 타원체 (중심, 반지름 xyz)
        MeshData Sphere(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& radii, int segments, int rings, uint32_t color);
        // p0 → p1 방향 원뿔대 (반지름 r0, r1). 닫힌 고체. 길쭉하면(길이가 지름의 2.5배 이상) 축 방향을 붓·결 방향으로 가진다.
        MeshData Limb(const DirectX::XMFLOAT3& p0, const DirectX::XMFLOAT3& p1, float r0, float r1, int segments, uint32_t color);
        // xz 평면 다각형(반시계든 시계든)을 y=0에서 높이 h로 세운 기둥. 닫힌 고체.
        MeshData Extrude(const std::vector<DirectX::XMFLOAT2>& outline, float h, uint32_t color);
    }

    struct MeshHandle
    {
        uint32_t vertexOffset = 0;
        uint32_t vertexCount = 0;
        uint32_t indexOffset = 0;
        uint32_t indexCount = 0;
        DirectX::XMFLOAT3 boundsCenter{ 0, 0, 0 };
        float boundsRadius = 0.0f;
    };

    class MeshPool
    {
    public:
        void Initialize(rhi::Device& device, uint32_t maxVertices, uint32_t maxIndices);
        MeshHandle Add(const MeshData& data);
        MeshHandle AddIndexOnly(const std::vector<uint32_t>& indices);  // 셰이더가 정점을 계산하는 격자 등

        uint32_t VertexSrv() const { return m_vertexSrv; }
        uint32_t SkinSrv() const { return m_skinSrv; }
        D3D12_INDEX_BUFFER_VIEW IndexView() const;
        D3D12_GPU_VIRTUAL_ADDRESS VertexAddress() const { return m_vertexBuffer->GetGPUVirtualAddress(); }
        D3D12_GPU_VIRTUAL_ADDRESS IndexAddress() const { return m_indexBuffer->GetGPUVirtualAddress(); }
        uint32_t VertexCount() const { return m_vertexCount; }
        uint32_t IndexCount() const { return m_indexCount; }

    private:
        rhi::Device*           m_device = nullptr;
        ComPtr<ID3D12Resource> m_vertexBuffer;
        ComPtr<ID3D12Resource> m_indexBuffer;
        ComPtr<ID3D12Resource> m_skinBuffer;    // 정점 풀과 같은 번호 (뼈대 메시만 채움)
        uint32_t m_vertexSrv = 0, m_skinSrv = 0;
        uint32_t m_maxVertices = 0, m_maxIndices = 0;
        uint32_t m_vertexCount = 0, m_indexCount = 0;
    };
}
