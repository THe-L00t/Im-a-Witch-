#include "WorldSelectScene.h"
#include "SceneManager.h"

namespace witch
{
    void WorldSelectScene::OnEnter(SceneContext& ctx)
    {
        m_selected = ctx.session.start.index;
    }

    void WorldSelectScene::Confirm(SceneContext& ctx)
    {
        ctx.session.start.index = m_selected;
        ctx.scenes.Request(SceneManager::NextInFlow(Id()));
    }

    void WorldSelectScene::OnUpdate(SceneContext& ctx, float /*dt*/)
    {
        // 씬 흐름만: Enter = 확정하고 인게임으로, Backspace = 꾸미기로
        if (ctx.input.WasPressed(VK_RETURN))
            Confirm(ctx);
        else if (ctx.input.WasPressed(VK_BACK))
            ctx.scenes.Request(SceneId::Customize);
    }

    void WorldSelectScene::OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl)
    {
        ClearBackBuffer(ctx, cl, 0x31395D);   // 달밤 남색 (기획안 7.1) — 그릴 것이 생길 때까지의 바탕
    }

    std::wstring WorldSelectScene::StatusText() const
    {
        return L"|  Enter 다음 · Backspace 뒤로";
    }
}
