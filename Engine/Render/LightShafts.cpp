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
        constexpr float kOpen = 0.55f;          // 햇빛이 닿는 칸 (틈 지도 값)
        constexpr float kMinArea = 0.05f;       // m² — 이보다 작은 틈(잎 끝)은 기둥 없음
        constexpr float kMaxArea = 1.0f;        // m² — 이보다 큰 곳은 빈터 (기둥이 아니라 그냥 밝은 곳)
        constexpr int   kMaxVerts = 10;         // 다각형 꼭짓점 수
        constexpr float kTop = 3.2f;            // 평면 위로 기둥 높이(m)
        constexpr float kInner = 0.55f;         // 속 기둥 크기 비율
        constexpr float kClosedCanopy = 0.65f;  // 수관 그늘 비율이 이 이상인 "어두운 숲"에서만 기둥

        float Cross(const XMFLOAT2& o, const XMFLOAT2& a, const XMFLOAT2& b)
        {
            return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
        }

        // 볼록 껍질 (Andrew monotone chain), 반시계
        std::vector<XMFLOAT2> Hull(std::vector<XMFLOAT2> p)
        {
            std::sort(p.begin(), p.end(), [](const XMFLOAT2& a, const XMFLOAT2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
            p.erase(std::unique(p.begin(), p.end(), [](const XMFLOAT2& a, const XMFLOAT2& b) { return a.x == b.x && a.y == b.y; }), p.end());
            if (p.size() < 3) return p;
            std::vector<XMFLOAT2> h(2 * p.size());
            size_t k = 0;
            for (size_t i = 0; i < p.size(); ++i)
            {
                while (k >= 2 && Cross(h[k - 2], h[k - 1], p[i]) <= 0) --k;
                h[k++] = p[i];
            }
            for (size_t i = p.size() - 1, t = k + 1; i > 0; --i)
            {
                while (k >= t && Cross(h[k - 2], h[k - 1], p[i - 1]) <= 0) --k;
                h[k++] = p[i - 1];
            }
            h.resize(k - 1);
            return h;
        }

        // 꼭짓점이 많으면, 지웠을 때 넓이가 가장 덜 줄어드는 것부터 지움
        void Simplify(std::vector<XMFLOAT2>& h, int maxVerts)
        {
            while (int(h.size()) > maxVerts)
            {
                size_t best = 0;
                float bestA = 1e30f;
                for (size_t i = 0; i < h.size(); ++i)
                {
                    const XMFLOAT2& a = h[(i + h.size() - 1) % h.size()];
                    const XMFLOAT2& c = h[(i + 1) % h.size()];
                    const float area = std::fabs(Cross(a, h[i], c));
                    if (area < bestA) { bestA = area; best = i; }
                }
                h.erase(h.begin() + long(best));
            }
        }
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
        Detect(grid);
    }

    void LightShafts::Detect(const std::vector<float>& grid)
    {
        const int n = int(kGridSize);
        const float cell = m_params.size / kGridSize;
        // 수관 그늘 비율: 숲 칸(값 >= 0) 중 햇빛이 안 닿는 칸. 지도의 15% 미만만 숲이면 숲이 아닌 것으로.
        int forestCells = 0, shaded = 0;
        for (float v : grid)
            if (v >= 0) { ++forestCells; if (v < kOpen) ++shaded; }
        m_closure = forestCells > int(grid.size() * 0.15f) ? float(shaded) / float(forestCells) : 0.0f;
        const bool darkForest = m_closure >= kClosedCanopy;

        std::vector<int> label(grid.size(), -1);
        std::vector<Beam> found;
        std::vector<int> stack;
        for (int start = 0; start < n * n && darkForest; ++start)
        {
            if (label[start] >= 0 || grid[start] < kOpen) continue;
            // 덩어리 (4방향 이웃)
            std::vector<XMFLOAT2> corners;
            int count = 0;
            stack.assign(1, start);
            label[start] = 1;
            while (!stack.empty())
            {
                const int c = stack.back();
                stack.pop_back();
                ++count;
                const int i = c % n, j = c / n;
                const float x0 = m_params.origin.x + i * cell, z0 = m_params.origin.y + j * cell;
                corners.insert(corners.end(), { { x0, z0 }, { x0 + cell, z0 }, { x0, z0 + cell }, { x0 + cell, z0 + cell } });
                const int nb[4] = { c - 1, c + 1, c - n, c + n };
                const bool ok[4] = { i > 0, i < n - 1, j > 0, j < n - 1 };
                for (int k = 0; k < 4; ++k)
                    if (ok[k] && label[nb[k]] < 0 && grid[nb[k]] >= kOpen) { label[nb[k]] = 1; stack.push_back(nb[k]); }
            }
            const float area = count * cell * cell;
            if (area < kMinArea || area > kMaxArea) continue;
            Beam b;
            b.poly = Hull(corners);
            if (b.poly.size() < 3) continue;
            Simplify(b.poly, kMaxVerts);
            for (const auto& p : b.poly) { b.centroid.x += p.x / b.poly.size(); b.centroid.y += p.y / b.poly.size(); }
            found.push_back(std::move(b));
        }

        // 이전 기둥과 짝 맞추기: 가까운 것은 모양만 갱신(세기 유지), 새것은 서서히 나타남, 없어진 것은 서서히 사라짐
        std::vector<bool> used(found.size(), false);
        for (Beam& old : m_beams)
        {
            old.target = 0;
            for (size_t f = 0; f < found.size(); ++f)
            {
                if (used[f]) continue;
                if (std::hypot(found[f].centroid.x - old.centroid.x, found[f].centroid.y - old.centroid.y) < 0.35f)
                {
                    old.poly = found[f].poly;
                    old.centroid = found[f].centroid;
                    old.target = 1;
                    used[f] = true;
                    break;
                }
            }
        }
        for (size_t f = 0; f < found.size(); ++f)
            if (!used[f]) { found[f].alpha = 0; found[f].target = 1; m_beams.push_back(std::move(found[f])); }
    }

    void LightShafts::Animate(float dt)
    {
        for (Beam& b : m_beams)
        {
            const float step = dt / 0.8f;   // 0.8초에 걸쳐 나타나고 사라짐
            b.alpha = b.target > b.alpha ? std::min(b.target, b.alpha + step) : std::max(b.target, b.alpha - step);
        }
        m_beams.erase(std::remove_if(m_beams.begin(), m_beams.end(), [](const Beam& b) { return b.target == 0 && b.alpha <= 0; }), m_beams.end());
    }

    uint32_t LightShafts::BuildVertices(rhi::Device& device, uint64_t& byteOffset) const
    {
        const XMFLOAT3 L = m_params.toSun;
        if (m_beams.empty() || L.y < 0.05f)
            return 0;
        size_t verts = 0;
        for (const Beam& b : m_beams) verts += b.poly.size() * 12 * 2;
        auto t = device.AllocateTransient(UINT64(verts) * 16, 16);
        float* out = reinterpret_cast<float*>(t.cpu);
        uint32_t count = 0;
        const float tTop = kTop / L.y, tMid = tTop * 0.55f;
        const float tBottom = (m_params.planeY - (m_params.groundY - 1.5f)) / L.y;
        const XMVECTOR vL = XMLoadFloat3(&L);

        auto emit = [&](FXMVECTOR p, float a)
        {
            XMFLOAT3 f; XMStoreFloat3(&f, p);
            out[count * 4 + 0] = f.x; out[count * 4 + 1] = f.y; out[count * 4 + 2] = f.z; out[count * 4 + 3] = a;
            ++count;
        };
        // 앞면 = 바깥 (시계 방향 앞면 규칙: cross(b-a, c-a)가 바깥을 향하게)
        auto tri = [&](FXMVECTOR a, FXMVECTOR b, FXMVECTOR c, float aa, float ab, float ac, FXMVECTOR outward)
        {
            if (XMVectorGetX(XMVector3Dot(XMVector3Cross(b - a, c - a), outward)) >= 0) { emit(a, aa); emit(b, ab); emit(c, ac); }
            else { emit(a, aa); emit(c, ac); emit(b, ab); }
        };

        for (const Beam& b : m_beams)
            for (int layer = 0; layer < 2; ++layer)   // 0 = 겉 기둥, 1 = 속 기둥 (겹쳐 더해져 2단)
            {
                const float scale = layer == 0 ? 1.0f : kInner;
                const size_t n = b.poly.size();
                const XMVECTOR c0 = XMVectorSet(b.centroid.x, m_params.planeY, b.centroid.y, 0);
                for (size_t i = 0; i < n; ++i)
                {
                    const XMFLOAT2& p0 = b.poly[i];
                    const XMFLOAT2& p1 = b.poly[(i + 1) % n];
                    const XMVECTOR q0 = c0 + (XMVectorSet(p0.x, m_params.planeY, p0.y, 0) - c0) * scale;
                    const XMVECTOR q1 = c0 + (XMVectorSet(p1.x, m_params.planeY, p1.y, 0) - c0) * scale;
                    const XMVECTOR outward = (q0 + q1) * 0.5f - c0;
                    const XMVECTOR b0 = q0 - vL * tBottom, b1 = q1 - vL * tBottom;
                    const XMVECTOR m0 = q0 + vL * tMid, m1 = q1 + vL * tMid;
                    const XMVECTOR h0 = q0 + vL * tTop, h1 = q1 + vL * tTop;
                    const float a = b.alpha;
                    tri(b0, b1, m1, a, a, a, outward); tri(b0, m1, m0, a, a, a, outward);       // 아래~가운데: 고른 세기
                    tri(m0, m1, h1, a, a, 0, outward); tri(m0, h1, h0, a, 0, 0, outward);       // 위 끝으로 사라짐
                }
            }
        byteOffset = t.offset;
        return count;
    }
}
