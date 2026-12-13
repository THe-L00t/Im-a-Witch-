#include "LightShafts.h"
#include "../RHI/Device.h"
#include "../RHI/D3D12Helpers.h"

#include <DirectXPackedVector.h>
#include <algorithm>
#include <cmath>
#include <cstring>

using namespace DirectX;

namespace witch
{
    namespace
    {
        constexpr float kOpen = 0.55f;   // 햇빛이 닿는 칸 (틈 지도 값)
    }

    void LightShafts::Initialize(rhi::Device& device)
    {
        m_device = &device;
        D3D12_RESOURCE_DESC td = dx::Tex2DDesc(DXGI_FORMAT_R16_FLOAT, kGridSize, kGridSize, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        UINT64 total = 0;
        device.Native()->GetCopyableFootprints(&td, 0, 1, 0, &m_footprint, nullptr, nullptr, &total);
        m_readback = device.CreateBuffer(total, D3D12_HEAP_TYPE_READBACK);
    }

    bool LightShafts::WantDetection(const Params& p) const
    {
        if (m_pending) return false;
        if (!m_haveResult) return true;
        const float cosA = p.toSun.x * m_params.toSun.x + p.toSun.y * m_params.toSun.y + p.toSun.z * m_params.toSun.z;
        const float moved = std::hypot(p.origin.x - m_params.origin.x, p.origin.y - m_params.origin.y);
        return cosA < std::cos(XMConvertToRadians(1.5f)) || moved > 1.0f || std::fabs(p.planeY - m_params.planeY) > 0.3f;
    }

    void LightShafts::RequestReadback(ID3D12GraphicsCommandList* cl, ID3D12Resource* gapMap, const Params& p, uint64_t frame)
    {
        auto b = dx::Transition(gapMap, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cl->ResourceBarrier(1, &b);
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        dst.pResource = m_readback.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = m_footprint;
        src.pResource = gapMap;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.SubresourceIndex = 0;
        cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        b = dx::Transition(gapMap, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cl->ResourceBarrier(1, &b);
        m_pending = true;
        m_pendingFrame = frame;
        m_pendingParams = p;
    }

    void LightShafts::Poll(uint64_t frame)
    {
        // 프레임 슬롯 2개: 2 프레임 뒤에는 그 명령 목록이 끝났음이 보장된다 (BeginFrame의 펜스 대기)
        if (!m_pending || frame < m_pendingFrame + rhi::Device::kFrameCount)
            return;
        void* mapped = nullptr;
        D3D12_RANGE range{ 0, SIZE_T(m_footprint.Footprint.RowPitch) * kGridSize };
        WITCH_CHECK(m_readback->Map(0, &range, &mapped));
        std::vector<float> grid(size_t(kGridSize) * kGridSize);
        for (uint32_t j = 0; j < kGridSize; ++j)
        {
            const auto* row = reinterpret_cast<const PackedVector::HALF*>(static_cast<const uint8_t*>(mapped) + size_t(j) * m_footprint.Footprint.RowPitch);
            for (uint32_t i = 0; i < kGridSize; ++i)
                grid[size_t(j) * kGridSize + i] = PackedVector::XMConvertHalfToFloat(row[i]);
        }
        D3D12_RANGE none{ 0, 0 };
        m_readback->Unmap(0, &none);
        m_pending = false;
        m_params = m_pendingParams;
        m_haveResult = true;

        // 수관 그늘 비율: 큐브 바로 위의 칸들 가운데, 숲 칸(값 >= 0) 중 햇빛이 안 닿는 칸. 숲 칸이 15% 미만이면 숲이 아닌 것으로.
        // 지도는 큐브보다 넓지만(해 방향 여유 4.5m) 큐브 위만 센다: 대체 경로의 그림자 맵은 큐브 범위만 덮어서
        // 그 바깥 칸은 늘 "햇빛이 닿음"으로 나온다 (예전에는 그 칸까지 세어 그늘 비율이 낮게 나왔다).
        const int n = int(kGridSize);
        const float half = std::max((m_params.size - 9.0f) * 0.5f, 1.0f) / m_params.size;   // 큐브 반변 ÷ 지도 한 변
        const int lo = std::max(0, int(std::floor(n * (0.5f - half)))), hi = std::min(n - 1, int(std::ceil(n * (0.5f + half))));
        int cells = 0, forestCells = 0, shaded = 0;
        for (int j = lo; j <= hi; ++j)
            for (int i = lo; i <= hi; ++i)
            {
                const float v = grid[size_t(j) * n + i];
                ++cells;
                if (v >= 0) { ++forestCells; if (v < kOpen) ++shaded; }
            }
        m_closure = forestCells > int(cells * 0.15f) ? float(shaded) / float(forestCells) : 0.0f;
    }
}
