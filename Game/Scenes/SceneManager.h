// SceneManager.h — 씬을 들고 있다가, 요청이 오면 프레임 첫머리에 바꿔 준다.
//
// 씬 바꾸기는 프레임 중간에 하지 않는다: Request는 적어 두기만 하고, 다음 Update의 첫머리에서
// 이전 씬의 OnExit → 새 씬의 OnEnter 순서로 바꾼다. 씬 객체는 한 번 만들면 끝까지 살아 있다
// (인게임으로 돌아와도 세계를 다시 만들지 않는다).
#pragma once

#include "Scene.h"

namespace witch
{
    class SceneManager
    {
    public:
        // 씬을 등록한다 (앱이 시작할 때 씬마다 한 번).
        void Register(std::unique_ptr<Scene> scene);

        // 다음 프레임 첫머리에 이 씬으로 바꾼다. 같은 프레임에 여러 번 부르면 마지막 요청만 남는다.
        void Request(SceneId id);

        // 흐름에서 다음 씬 (타이틀 → 꾸미기 → 시작 지형 → 인게임). 인게임의 다음은 인게임이다.
        static SceneId NextInFlow(SceneId id);

        // (요청이 있으면) 씬 바꾸기 → 지금 씬 갱신. 이번에 씬을 바꿨으면 true (들어가며 불러오느라 시간이 걸렸을 수 있다).
        bool Update(SceneContext& ctx, float dt);
        void Render(SceneContext& ctx, ID3D12GraphicsCommandList* cl);
        void Resize(SceneContext& ctx, UINT width, UINT height);
        void Shutdown(SceneContext& ctx);

        Scene*  Current() const { return m_current; }
        bool    HasCurrent() const { return m_current != nullptr; }
        SceneId CurrentId() const { return m_current ? m_current->Id() : SceneId::Count; }

    private:
        bool Switch(SceneContext& ctx, SceneId id);

        static constexpr size_t kCount = size_t(SceneId::Count);
        std::unique_ptr<Scene> m_scenes[kCount];
        bool    m_entered[kCount] = {};      // 한 번이라도 들어온 씬 (끝낼 때 OnShutdown을 부를 대상)
        Scene*  m_current = nullptr;
        SceneId m_pending = SceneId::Count;  // Count = 요청 없음
    };
}
