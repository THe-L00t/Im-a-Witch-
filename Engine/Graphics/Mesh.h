// Mesh.h — 정점·인덱스 버퍼 묶음과 기본 도형 생성.
#pragma once

#include "../Core/Common.h"

namespace witch
{
    class GraphicsDevice;

    struct Vertex
    {
        DirectX::XMFLOAT3 position;
        DirectX::XMFLOAT3 normal;
        DirectX::XMFLOAT3 color;   // 선형 색

        static const D3D12_INPUT_ELEMENT_DESC kLayout[3];
    };

    struct MeshData
    {
        std::vector<Vertex>   vertices;
        std::vector<uint32_t> indices;

        void Append(const MeshData& other);
    };

    class Mesh
    {
    public:
        void Create(GraphicsDevice& gfx, const MeshData& data);
        void Draw(ID3D12GraphicsCommandList* cl, UINT instanceCount = 1) const;
        UINT IndexCount() const { return m_indexCount; }

    private:
        ComPtr<ID3D12Resource>   m_vb;
        ComPtr<ID3D12Resource>   m_ib;
        D3D12_VERTEX_BUFFER_VIEW m_vbv{};
        D3D12_INDEX_BUFFER_VIEW  m_ibv{};
        UINT                     m_indexCount = 0;
    };

    namespace MeshGen
    {
        // 축 정렬 상자. center 기준, halfExtents 반지름. 면마다 법선이 따로 있다.
        MeshData Box(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& halfExtents, const DirectX::XMFLOAT3& colorLinear);
    }

    // sRGB 0~255 색을 선형 0~1로.
    DirectX::XMFLOAT3 SrgbToLinear(uint32_t rgbHex);
}
