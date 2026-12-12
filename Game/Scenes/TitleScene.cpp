#include "TitleScene.h"
#include "SceneManager.h"

namespace witch
{
    void TitleScene::OnEnter(SceneContext& /*ctx*/)
    {
        m_selected = Menu::NewGame;
    }

    void TitleScene::OnUpdate(SceneContext& ctx, float /*dt*/)
    {
        // 씬 흐름만: Enter = 다음 씬 (캐릭터 꾸미기)
        if (ctx.input.WasPressed(VK_RETURN))
            ctx.scenes.Request(SceneManager::NextInFlow(Id()));
    }

    void TitleScene::OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl)
    {
        ClearBackBuffer(ctx, cl, 0xE3CDB8);   // 고서 양피지 (기획안 7.1) — 그릴 것이 생길 때까지의 바탕
    }

    std::wstring TitleScene::StatusText() const
    {
        return L"|  Enter 다음";
    }
}
