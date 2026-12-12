#include "SceneManager.h"
#include "../../Engine/Render/Mesh.h"   // SrgbToLinear

namespace witch
{
    const wchar_t* SceneName(SceneId id)
    {
        switch (id)
        {
        case SceneId::Title:       return L"타이틀";
        case SceneId::Customize:   return L"커스터마이징";
        case SceneId::WorldSelect: return L"우리 마을은 어디에...?";   // 사용자 지시 (2026-12-12): "지형 선택"은 투박하다
        case SceneId::InGame:      return L"인게임";
        default:                   return L"?";
        }
    }

    void Scene::ClearBackBuffer(SceneContext& ctx, ID3D12GraphicsCommandList* cl, uint32_t srgbHex)
    {
        // 백버퍼의 RTV는 sRGB 형식이라 지우는 색은 선형 값으로 준다
        const DirectX::XMFLOAT3 c = SrgbToLinear(srgbHex);
        const float color[4] = { c.x, c.y, c.z, 1.0f };
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = ctx.device.BackBufferRtv();
        cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        cl->ClearRenderTargetView(rtv, color, 0, nullptr);
    }

    void SceneManager::Register(std::unique_ptr<Scene> scene)
    {
        const size_t i = size_t(scene->Id());
        if (i >= kCount)
            throw std::runtime_error("SceneManager: invalid scene id");
        m_scenes[i] = std::move(scene);
    }

    void SceneManager::Request(SceneId id)
    {
        if (size_t(id) < kCount && m_scenes[size_t(id)])
            m_pending = id;
    }

    SceneId SceneManager::NextInFlow(SceneId id)
    {
        switch (id)
        {
        case SceneId::Title:       return SceneId::Customize;
        case SceneId::Customize:   return SceneId::WorldSelect;
        case SceneId::WorldSelect: return SceneId::InGame;
        default:                   return SceneId::InGame;
        }
    }

    bool SceneManager::Switch(SceneContext& ctx, SceneId id)
    {
        Scene* next = m_scenes[size_t(id)].get();
        if (!next || next == m_current)
            return false;
        if (m_current)
            m_current->OnExit(ctx);
        m_current = next;
        m_entered[size_t(id)] = true;
        LogLine(L"[scene] → %s", SceneName(id));
        m_current->OnEnter(ctx);
        return true;
    }

    bool SceneManager::Update(SceneContext& ctx, float dt)
    {
        bool switched = false;
        if (m_pending != SceneId::Count)
        {
            const SceneId id = m_pending;
            m_pending = SceneId::Count;
            switched = Switch(ctx, id);
        }
        if (m_current)
            m_current->OnUpdate(ctx, dt);
        return switched;
    }

    void SceneManager::Render(SceneContext& ctx, ID3D12GraphicsCommandList* cl)
    {
        if (m_current)
            m_current->OnRender(ctx, cl);
    }

    void SceneManager::Resize(SceneContext& ctx, UINT width, UINT height)
    {
        if (m_current)
            m_current->OnResize(ctx, width, height);
    }

    void SceneManager::Shutdown(SceneContext& ctx)
    {
        if (m_current)
            m_current->OnExit(ctx);
        m_current = nullptr;
        for (size_t i = 0; i < kCount; ++i)
            if (m_scenes[i] && m_entered[i])
                m_scenes[i]->OnShutdown(ctx);
    }
}
