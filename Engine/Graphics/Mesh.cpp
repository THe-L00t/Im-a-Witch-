#include "Mesh.h"
#include "GraphicsDevice.h"

#include <cmath>

using namespace DirectX;

namespace witch
{
    const D3D12_INPUT_ELEMENT_DESC Vertex::kLayout[3] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, normal),   D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, color),    D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    void MeshData::Append(const MeshData& other)
    {
        const uint32_t base = static_cast<uint32_t>(vertices.size());
        vertices.insert(vertices.end(), other.vertices.begin(), other.vertices.end());
        indices.reserve(indices.size() + other.indices.size());
        for (uint32_t i : other.indices)
            indices.push_back(base + i);
    }

    void Mesh::Create(GraphicsDevice& gfx, const MeshData& data)
    {
        const UINT64 vbBytes = sizeof(Vertex) * data.vertices.size();
        const UINT64 ibBytes = sizeof(uint32_t) * data.indices.size();

        m_vb = gfx.CreateStaticBuffer(data.vertices.data(), vbBytes, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        m_ib = gfx.CreateStaticBuffer(data.indices.data(), ibBytes, D3D12_RESOURCE_STATE_INDEX_BUFFER);

        m_vbv.BufferLocation = m_vb->GetGPUVirtualAddress();
        m_vbv.SizeInBytes = static_cast<UINT>(vbBytes);
        m_vbv.StrideInBytes = sizeof(Vertex);

        m_ibv.BufferLocation = m_ib->GetGPUVirtualAddress();
        m_ibv.SizeInBytes = static_cast<UINT>(ibBytes);
        m_ibv.Format = DXGI_FORMAT_R32_UINT;

        m_indexCount = static_cast<UINT>(data.indices.size());
    }

    void Mesh::Draw(ID3D12GraphicsCommandList* cl, UINT instanceCount) const
    {
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cl->IASetVertexBuffers(0, 1, &m_vbv);
        cl->IASetIndexBuffer(&m_ibv);
        cl->DrawIndexedInstanced(m_indexCount, instanceCount, 0, 0, 0);
    }

    MeshData MeshGen::Box(const XMFLOAT3& c, const XMFLOAT3& he, const XMFLOAT3& color)
    {
        // 면마다 법선 n과 위 방향 v. 오른쪽 u = n × v 로 잡으면
        // 바깥에서 봤을 때 (-u-v) → (-u+v) → (+u+v) 순서가 시계 방향(앞면)이 된다.
        struct Face { XMFLOAT3 n, v; };
        const Face faces[6] =
        {
            { { 1, 0, 0 }, { 0, 1, 0 } }, { { -1, 0, 0 }, { 0, 1, 0 } },
            { { 0, 1, 0 }, { 0, 0, 1 } }, { { 0, -1, 0 }, { 0, 0, 1 } },
            { { 0, 0, 1 }, { 0, 1, 0 } }, { { 0, 0, -1 }, { 0, 1, 0 } },
        };

        MeshData m;
        for (const Face& f : faces)
        {
            XMVECTOR n = XMLoadFloat3(&f.n);
            XMVECTOR v = XMLoadFloat3(&f.v);
            XMVECTOR u = XMVector3Cross(n, v);
            XMVECTOR h = XMLoadFloat3(&he);
            XMVECTOR cen = XMLoadFloat3(&c);

            const uint32_t base = static_cast<uint32_t>(m.vertices.size());
            const float su[4] = { -1, -1, 1, 1 };
            const float sv[4] = { -1, 1, 1, -1 };
            for (int k = 0; k < 4; ++k)
            {
                XMVECTOR p = cen + (n + u * su[k] + v * sv[k]) * h;
                Vertex vert{};
                XMStoreFloat3(&vert.position, p);
                vert.normal = f.n;
                vert.color = color;
                m.vertices.push_back(vert);
            }
            const uint32_t idx[6] = { 0, 1, 2, 0, 2, 3 };
            for (uint32_t i : idx)
                m.indices.push_back(base + i);
        }
        return m;
    }

    XMFLOAT3 SrgbToLinear(uint32_t hex)
    {
        auto ch = [](uint32_t v) {
            float c = static_cast<float>(v & 0xFF) / 255.0f;
            return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        };
        return { ch(hex >> 16), ch(hex >> 8), ch(hex) };
    }
}
