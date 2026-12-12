// LightShafts.h — 숲의 빛 기둥 (애니풍 갓레이).
//
// 일반 갓레이(공기를 걸으며 빛을 모음)가 아니라, 빛 기둥을 모양이 정해진 메시로 그린다.
//  1) 틈 찾기: GPU가 수관 아래 평면(큐브 지면 + 1.3m)에서 햇빛이 닿는 곳을 128×128 지도로 그린다 (실제 그림자 기준).
//     해가 1.5° 움직이거나 큐브가 1m 움직였을 때만 → 매 프레임 바뀌지 않아 흔들리지 않는다.
//  2) CPU가 지도를 읽어 틈 덩어리를 묶고, 너무 작거나(잎 끝 틈) 너무 큰 것(빈터)은 버리고, 볼록 다각형으로 정리.
//  3) 다각형을 해 방향으로 늘인 기둥 = 겉 기둥 + 속 기둥(2단). 경계는 메시 모서리 그 자체 (노이즈 없는 직선).
//  4) 기둥은 서서히 나타나고 사라진다 (틈이 열리고 닫힐 때).
// 숲 밀도(지면 지도 알파)가 낮은 곳 — 탁 트인 곳·외딴 나무 — 에서는 틈 지도가 0이라 기둥이 없다.
#pragma once

#include "../Core/Common.h"

namespace witch
{
    namespace rhi { class Device; }

    class LightShafts
    {
    public:
        static constexpr uint32_t kGridSize = 128;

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
        // 복사가 끝났으면(2 프레임 뒤) 읽어서 기둥을 갱신
        void Poll(uint64_t frame);
        void Animate(float dt);
        // 기둥 메시를 프레임 업로드 영역에 쓴다. 정점 수 0이면 그릴 것 없음.
        uint32_t BuildVertices(rhi::Device& device, uint64_t& byteOffset) const;
        size_t   BeamCount() const { return m_beams.size(); }
        // 실제로 잰 수관 그늘 비율 (틈 지도의 숲 칸 중 햇빛이 안 닿는 비율). 숲 칸이 적으면 0.
        float    CanopyClosure() const { return m_closure; }

    private:
        struct Beam
        {
            std::vector<DirectX::XMFLOAT2> poly;   // 평면 위 볼록 다각형 (xz)
            DirectX::XMFLOAT2 centroid{ 0, 0 };
            float alpha = 0, target = 1;
        };

        void Detect(const std::vector<float>& grid);

        rhi::Device*           m_device = nullptr;
        ComPtr<ID3D12Resource> m_readback;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT m_footprint{};
        bool     m_pending = false, m_haveResult = false;
        uint64_t m_pendingFrame = 0;
        Params   m_pendingParams, m_params;   // 요청 때 값 / 지금 기둥이 기준한 값
        std::vector<Beam> m_beams;
        float    m_closure = 0.0f;
    };
}
