// WitchGame.h — 게임 본체. 지금은 엔진 바탕 확인용: 시험 세계를 디오라마 큐브로 보며 주인공 대역이 걷고 채집·대화 동작을 한다.
#pragma once

#include "../Engine/Core/Application.h"
#include "../Engine/Render/Renderer.h"
#include "../Engine/Anim/Animation.h"
#include "GameClock.h"
#include "WitchModel.h"
#include "WorldGen.h"

namespace witch
{
    class WitchGame : public Application
    {
    public:
        WitchGame();

    protected:
        void OnInit() override;
        void OnUpdate(float dt) override;
        void OnRender(ID3D12GraphicsCommandList* cl) override;
        void OnResize(UINT width, UINT height) override;
        void OnShutdown() override;
        std::wstring StatusText() const override;

    private:
        enum class Action { Free, Gather, Talk };

        Renderer      m_renderer;
        World         m_world;

        DioramaCube   m_cube;
        DioramaCamera m_camera;
        GameClock     m_clock;
        float         m_timeSpeed = 1.0f;
        bool          m_lockCube = false;
        float         m_forestMood = 0.0f;     // 0 = 트인 곳, 1 = 숲 안 (조명 연출·빛 기둥)
        float         m_beamOverride = -1.0f;
        bool          m_firstUpdate = true;
        double        m_frameTimeSum = 0;    // 프레임 시간 측정 (처음 60프레임 제외)
        double        m_cpuBatchSum = 0, m_cpuRecordSum = 0;   // 렌더러 CPU 시간 합 (같은 구간)
        uint32_t      m_frameCount = 0;
        DirectX::XMFLOAT2 m_lockedCenter{ 0, 0 };

        // 주인공 (뼈대 캐릭터)
        WitchAsset               m_witch;
        std::vector<ModelPart>   m_witchParts;
        Animator                 m_animator;
        std::vector<DirectX::XMFLOAT4> m_boneRows;
        std::vector<SkinnedDraw> m_skinned;
        Action                   m_action = Action::Free;
        DirectX::XMFLOAT3        m_playerPos{ 0, 0, 0 };
        float                    m_playerYaw = 0.0f;
    };
}
