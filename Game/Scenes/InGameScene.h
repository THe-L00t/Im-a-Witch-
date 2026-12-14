// InGameScene.h — 인게임 씬. 지금은 엔진 바탕 확인용: 시험 세계를 디오라마 큐브로 보며 주인공 대역이 걷고 채집·대화 동작을 한다.
//
// 밤낮: GameClock이 시각을 흘리고 그 시각의 조명(해·달·환경광·하늘)을 정한다. 키: T 빨리 감기(×60), [ ] 한 시간 뒤로/앞으로.
//
// 세계와 주인공은 처음 들어올 때 한 번 만든다 (Load). 다른 씬에 다녀와도 다시 만들지 않고,
// 그동안 게임 시계와 동작은 멈춰 있다 (이 씬의 OnUpdate가 불리지 않으므로).
//
// 자동 확인용 실행 인자:
//   --time 10.7 --yaw-step 7 --pos 0.35,-0.55 --pitch 35 --distance 49.35 --fov 28.4 --lock-cube 0,0
//     (큐브 전체가 보이는 전경. 거리 49.35 = 큐브를 넓히기 전의 21 × kCubeScale)
//   --time-speed 240 (시간 흐름 배율: 240이면 하루가 2.5초)
//   --yaw-deg 20 --target-height 1.0 --look 0.5,0.2 (근접 캡처)
//   --anim idle|walk|gather|talk --anim-time 0.9 (그 자세로 멈춤)
//   --walk-to 3.3,1.4 (주인공이 그 자리까지 걸어가서 선다)
//   --beams 0.8 (빛 기둥 세기 고정. 없으면 숲 연출대로)
//   --freeze-time 3.5 (바람·물의 시간을 그 초에 멈춘다)   --wind 1 --wind-dir 30 (바람 세기·방향, WitchGame)
#pragma once

#include "Scene.h"
#include "../../Engine/Anim/Animation.h"
#include "../GameClock.h"
#include "../WitchModel.h"
#include "../WorldGen.h"

namespace witch
{
    class InGameScene : public Scene
    {
    public:
        SceneId Id() const override { return SceneId::InGame; }

        void OnEnter(SceneContext& ctx) override;
        void OnUpdate(SceneContext& ctx, float dt) override;
        void OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl) override;
        void OnShutdown(SceneContext& ctx) override;
        std::wstring StatusText() const override;

    private:
        enum class Action { Free, Gather, Talk };

        void Load(SceneContext& ctx);            // 세계·주인공 만들기 + 실행 인자 (한 번)
        void BuildPlayer(Renderer& renderer);    // 주인공 메시·재질·뼈대
        void ApplyArguments();                   // 자동 확인용 실행 인자

        void UpdateCamera(const Input& in, float dt);
        void UpdateClock(const Input& in, float dt);
        void UpdatePlayer(const Input& in, float dt);
        void UpdateForestMood(const Renderer& renderer, const DirectX::XMFLOAT3& focus, float dt);
        void SubmitPlayer();                     // 뼈 행렬 → 렌더러가 그릴 목록
        DirectX::XMFLOAT3 CubeFocus() const;     // 큐브가 따라갈 점 (주인공, 또는 --lock-cube로 고정한 곳)

        bool          m_loaded = false;
        World         m_world;

        DioramaCube   m_cube;
        DioramaCamera m_camera;
        GameClock     m_clock;
        float         m_timeSpeed = 1.0f;      // 시간 흐름 배율 (T로 ×60, --time-speed)
        DayPhase      m_phase = DayPhase::Day; // 지난 프레임의 단계 (바뀌는 순간을 알려고)
        double        m_time = 0.0;            // 이 씬에서 흐른 시간 (초). 바람·물 같은 움직임의 기준
        double        m_freezeTime = -1.0;     // 0 이상이면 m_time을 그 값에 멈춘다 (--freeze-time)
        bool          m_lockCube = false;
        float         m_forestMood = 0.0f;     // 0 = 트인 곳, 1 = 숲 안 (조명 연출·빛 기둥)
        float         m_beamOverride = -1.0f;
        bool          m_firstUpdate = true;
        DirectX::XMFLOAT2 m_lockedCenter{ 0, 0 };
        bool          m_autoWalk = false;      // --walk-to: 목표까지 스스로 걷는 중
        DirectX::XMFLOAT2 m_walkTarget{ 0, 0 };

        // 측정 (처음 60프레임 제외): 프레임 시간, 렌더러 CPU 시간
        double        m_frameTimeSum = 0;
        double        m_cpuBatchSum = 0, m_cpuRecordSum = 0;
        uint32_t      m_frameCount = 0;
        RenderStats   m_lastStats;             // 마지막으로 그린 프레임 (창 제목용)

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
