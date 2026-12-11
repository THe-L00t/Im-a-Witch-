#include "Heightfield.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    void Heightfield::Create(uint32_t width, uint32_t height, float cellSize, XMFLOAT2 origin)
    {
        m_width = width;
        m_height = height;
        m_cellSize = cellSize;
        m_origin = origin;
        m_data.assign(size_t(width) * height, 0.0f);
    }

    float Heightfield::Texel(int x, int z) const
    {
        x = std::clamp(x, 0, int(m_width) - 1);
        z = std::clamp(z, 0, int(m_height) - 1);
        return m_data[size_t(z) * m_width + size_t(x)];
    }

    float Heightfield::SampleHeight(float wx, float wz) const
    {
        const float tx = (wx - m_origin.x) / m_cellSize;
        const float tz = (wz - m_origin.y) / m_cellSize;
        const float ix = std::floor(tx), iz = std::floor(tz);
        const float fx = tx - ix, fz = tz - iz;
        const int x = int(ix), z = int(iz);
        const float h00 = Texel(x, z), h10 = Texel(x + 1, z), h01 = Texel(x, z + 1), h11 = Texel(x + 1, z + 1);
        if (fz > fx)   // 삼각형 (00, 01, 11)
            return h00 + fz * (h01 - h00) + fx * (h11 - h01);
        return h00 + fx * (h10 - h00) + fz * (h11 - h10);   // 삼각형 (00, 11, 10)
    }

    XMFLOAT3 Heightfield::SampleNormal(float wx, float wz) const
    {
        const float e = m_cellSize;
        const float dx = SampleHeight(wx + e, wz) - SampleHeight(wx - e, wz);
        const float dz = SampleHeight(wx, wz + e) - SampleHeight(wx, wz - e);
        XMFLOAT3 n;
        XMStoreFloat3(&n, XMVector3Normalize(XMVectorSet(-dx, 2.0f * e, -dz, 0)));
        return n;
    }
}
