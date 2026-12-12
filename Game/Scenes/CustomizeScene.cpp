#include "CustomizeScene.h"
#include "SceneManager.h"

namespace witch
{
    void CustomizeScene::OnEnter(SceneContext& ctx)
    {
        m_draft = ctx.session.player;
        m_step = Step::Appearance;
    }

    void CustomizeScene::Confirm(SceneContext& ctx)
    {
        ctx.session.player = m_draft;
        ctx.scenes.Request(SceneManager::NextInFlow(Id()));
    }

    void CustomizeScene::OnUpdate(SceneContext& ctx, float /*dt*/)
    {
        // 씬 흐름만: Enter = 확정하고 다음 씬 (시작 지형), Backspace = 타이틀로
        if (ctx.input.WasPressed(VK_RETURN))
            Confirm(ctx);
        else if (ctx.input.WasPressed(VK_BACK))
            ctx.scenes.Request(SceneId::Title);
    }

    void CustomizeScene::OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl)
    {
        ClearBackBuffer(ctx, cl, 0x5A4558);   // 저녁 자두 (기획안 7.1) — 그릴 것이 생길 때까지의 바탕
    }

    std::wstring CustomizeScene::StatusText() const
    {
        return L"|  Enter 다음 · Backspace 뒤로";
    }
}
