// WitchGame.h — 게임 앱. 렌더러와 씬들을 들고, 프레임마다 지금 씬에 일을 넘긴다.
//
// 씬 (Game/Scenes): 타이틀 → 커스터마이징 → "우리 마을은 어디에...?"(시작 지형 정하기) → 인게임. 지금 내용이 있는 것은 인게임뿐이라 기본 시작 씬도 인게임이다.
//
// 실행 인자:
//   --scene title|customize|world|ingame   시작 씬 (기본 ingame)
//   --scene-tour <N>                       N프레임마다 흐름의 다음 씬으로 넘어가며 돈다 (자동 확인용)
//   렌더러 조절값: WitchGame.cpp의 ApplyRenderArguments
// 디버그 키: F1 타이틀 · F2 커스터마이징 · F3 우리 마을은 어디에...? · F4 인게임 · Esc 끝내기
#pragma once

#include "../Engine/Core/Application.h"
#include "../Engine/Render/Renderer.h"
#include "Scenes/SceneManager.h"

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
        SceneContext Context();          // 씬에 넘길 엔진 기능·공유 값 묶음
        void ApplyRenderArguments();     // 렌더러 조절값 실행 인자
        void LoadBrushStrokes();         // 붓 자국 그림을 폴더에서 읽어 렌더러에 넘긴다

        Renderer     m_renderer;
        SceneManager m_scenes;
        GameSession  m_session;          // 씬 사이에 넘기는 값 (주인공 꾸미기, 시작 지형)

        uint32_t     m_tourInterval = 0; // --scene-tour: 0 = 끔
        uint32_t     m_tourFrames = 0;
    };
}
