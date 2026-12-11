// Heightfield.h — 하나로 이어진 맵의 높이 지형 (기획안 4.2.4, 모델링 규칙 8).
//
// CPU 사본(게임 로직: 발 높이, 식물 배치)과 GPU 텍스처(R32F)를 같이 둔다.
// 높이 보간은 "셀마다 (0,0)-(1,1) 대각선으로 나눈 삼각형"으로 CPU·셰이더·지형 격자가 모두 같은 식을 쓴다.
// → 지형 윗면과 큐브 옆면 단면 벽의 윗선이 정확히 맞는다.
#pragma once

#include "../Core/Common.h"

namespace witch
{
    class Heightfield
    {
    public:
        void Create(uint32_t width, uint32_t height, float cellSize, DirectX::XMFLOAT2 origin);

        uint32_t Width() const { return m_width; }
        uint32_t Height() const { return m_height; }
        float    CellSize() const { return m_cellSize; }
        DirectX::XMFLOAT2 Origin() const { return m_origin; }
        DirectX::XMFLOAT2 WorldSize() const { return { m_cellSize * (m_width - 1), m_cellSize * (m_height - 1) }; }

        float& At(uint32_t x, uint32_t z) { return m_data[size_t(z) * m_width + x]; }
        float  At(uint32_t x, uint32_t z) const { return m_data[size_t(z) * m_width + x]; }
        const std::vector<float>& Data() const { return m_data; }

        float SampleHeight(float worldX, float worldZ) const;     // 삼각형 보간 (셰이더와 같은 식)
        DirectX::XMFLOAT3 SampleNormal(float worldX, float worldZ) const;

    private:
        float Texel(int x, int z) const;
        uint32_t m_width = 0, m_height = 0;
        float m_cellSize = 1.0f;
        DirectX::XMFLOAT2 m_origin{ 0, 0 };
        std::vector<float> m_data;
    };
}
