// LightShafts.h — 숲의 빛줄기를 위한 수관 재기.
//
// 빛줄기 자체는 셰이더가 그린다 (Shaders/Shafts.hlsl): 수관 아래 평면의 "틈 지도"를 흐려 마스크를 만들고,
// 픽셀마다 시선을 따라 그 마스크를 적분한다. 이 클래스는 그 틈 지도를 가끔 CPU로 읽어 **수관 그늘 비율**을 잰다.
// 게임은 그 값으로 "여기가 어두운 숲 속인가"를 정한다 (숲 연출: 조명과 빛줄기의 세기 — InGameScene).
//  - 읽는 때: 해가 1.5° 움직였거나 큐브가 1m 움직였을 때만.
//  - 숲 밀도(지면 지도 알파)가 낮은 곳 — 탁 트인 곳·외딴 나무 — 의 칸은 지도 값이 -1이라 셈에서 빠진다.
//
// (2026-12-13 이전에는 여기서 틈 덩어리를 볼록 다각형으로 묶어 해 방향 각기둥 메시를 만들었다.
//  각진 반투명 기둥이 수관 위까지 솟아 어색했다 — 사용자 지적. 지금 방식으로 바꿨다: 기술/아케인풍_렌더링_조사.md §8.6.)
#pragma once

#include "../Core/Common.h"

namespace witch
{
    namespace rhi { class Device; }

    class LightShafts
    {
    public:
        static constexpr uint32_t kGridSize = 128;   // 틈 지도 한 변 (Shafts.hlsl kMaskTexel과 같아야 한다)

        struct Params
        {
            DirectX::XMFLOAT2 origin{ 0, 0 };   // 지도 시작 (세계 xz)
            float             size = 17.0f;     // 지도 한 변(m)
            float             planeY = 0.0f;    // 수관 아래 평면 높이
            float             groundY = 0.0f;   // 큐브 지면
            DirectX::XMFLOAT3 toSun{ 0, 1, 0 };
        };

        void Initialize(rhi::Device& device);
        bool WantDetection(const Params& p) const;
        // 틈 지도(R16_FLOAT, kGridSize²)를 읽기 버퍼로 복사 (지도는 PIXEL_SHADER_RESOURCE 상태여야 함)
        void RequestReadback(ID3D12GraphicsCommandList* cl, ID3D12Resource* gapMap, const Params& p, uint64_t frame);
        // 복사가 끝났으면(2 프레임 뒤) 읽어서 수관 그늘 비율을 갱신
        void Poll(uint64_t frame);
        // 실제로 잰 수관 그늘 비율 (틈 지도의 숲 칸 중 햇빛이 안 닿는 비율). 숲 칸이 적으면 0.
        float CanopyClosure() const { return m_closure; }

    private:
        rhi::Device*           m_device = nullptr;
        ComPtr<ID3D12Resource> m_readback;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT m_footprint{};
        bool     m_pending = false, m_haveResult = false;
        uint64_t m_pendingFrame = 0;
        Params   m_pendingParams, m_params;   // 요청 때 값 / 지금 값이 기준한 값
        float    m_closure = 0.0f;
    };
}
