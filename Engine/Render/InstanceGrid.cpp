#include "InstanceGrid.h"
#include "Mesh.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    Instance Instance::Make(FXMMATRIX world, uint32_t mesh, uint32_t material, const MeshHandle& h)
    {
        Instance inst{};
        XMFLOAT4X4 t;
        XMStoreFloat4x4(&t, XMMatrixTranspose(world));
        inst.rows[0] = { t._11, t._12, t._13, t._14 };
        inst.rows[1] = { t._21, t._22, t._23, t._24 };
        inst.rows[2] = { t._31, t._32, t._33, t._34 };

        XMVECTOR c = XMVector3Transform(XMLoadFloat3(&h.boundsCenter), world);
        const float sx = XMVectorGetX(XMVector3Length(world.r[0]));
        const float sy = XMVectorGetX(XMVector3Length(world.r[1]));
        const float sz = XMVectorGetX(XMVector3Length(world.r[2]));
        XMStoreFloat3(&inst.boundsCenter, c);
        inst.boundsRadius = h.boundsRadius * std::max({ sx, sy, sz });
        inst.mesh = mesh;
        inst.material = material;
        return inst;
    }

    void InstanceGrid::Create(XMFLOAT2 origin, XMFLOAT2 size, float cellSize)
    {
        m_origin = origin;
        m_cellSize = cellSize;
        m_cellsX = std::max(1, int(std::ceil(size.x / cellSize)));
        m_cellsZ = std::max(1, int(std::ceil(size.y / cellSize)));
        for (Tier* t : { &m_small, &m_large })
        {
            t->cells.assign(size_t(m_cellsX) * m_cellsZ, {});
            t->maxRadius = 0.0f;
        }
        m_instances.clear();
    }

    void InstanceGrid::Add(const Instance& inst)
    {
        int cx = std::clamp(int((inst.boundsCenter.x - m_origin.x) / m_cellSize), 0, m_cellsX - 1);
        int cz = std::clamp(int((inst.boundsCenter.z - m_origin.y) / m_cellSize), 0, m_cellsZ - 1);
        Tier& tier = inst.boundsRadius >= kLargeRadius ? m_large : m_small;
        tier.cells[size_t(cz) * m_cellsX + cx].push_back(static_cast<uint32_t>(m_instances.size()));
        tier.maxRadius = std::max(tier.maxRadius, inst.boundsRadius);
        m_instances.push_back(inst);
    }

    void InstanceGrid::GatherTier(const Tier& tier, const XMFLOAT3& mn, const XMFLOAT3& mx, std::vector<const Instance*>& out) const
    {
        // 칸에는 중심만 넣었으므로, 이 등급에서 가장 큰 반지름만큼 넓혀서 칸을 고른다.
        const float r = tier.maxRadius;
        const int x0 = std::clamp(int(std::floor((mn.x - r - m_origin.x) / m_cellSize)), 0, m_cellsX - 1);
        const int x1 = std::clamp(int(std::floor((mx.x + r - m_origin.x) / m_cellSize)), 0, m_cellsX - 1);
        const int z0 = std::clamp(int(std::floor((mn.z - r - m_origin.y) / m_cellSize)), 0, m_cellsZ - 1);
        const int z1 = std::clamp(int(std::floor((mx.z + r - m_origin.y) / m_cellSize)), 0, m_cellsZ - 1);

        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x)
                for (uint32_t i : tier.cells[size_t(z) * m_cellsX + x])
                {
                    const Instance& in = m_instances[i];
                    const XMFLOAT3& c = in.boundsCenter;
                    const float dx = std::max({ mn.x - c.x, 0.0f, c.x - mx.x });
                    const float dy = std::max({ mn.y - c.y, 0.0f, c.y - mx.y });
                    const float dz = std::max({ mn.z - c.z, 0.0f, c.z - mx.z });
                    if (dx * dx + dy * dy + dz * dz <= in.boundsRadius * in.boundsRadius)
                        out.push_back(&in);
                }
    }

    void InstanceGrid::Gather(const XMFLOAT3& mn, const XMFLOAT3& mx, std::vector<const Instance*>& out) const
    {
        GatherTier(m_small, mn, mx, out);
        GatherTier(m_large, mn, mx, out);
    }

    void InstanceGrid::GatherLarge(const XMFLOAT3& mn, const XMFLOAT3& mx, std::vector<const Instance*>& out) const
    {
        GatherTier(m_large, mn, mx, out);
    }
}
