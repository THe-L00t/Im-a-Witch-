// TitleScene.h — 타이틀 씬 (기획안 5.1의 1단계 "시작").
//
// 지금은 클래스 구성만 있다: 화면에 그리는 것도, 메뉴 동작도 없다.
// 앞으로 채울 것: 타이틀 그림, 메뉴(새로 시작·이어 하기·설정·끝내기), 저장 파일 확인.
#pragma once

#include "Scene.h"

namespace witch
{
    class TitleScene : public Scene
    {
    public:
        SceneId Id() const override { return SceneId::Title; }

        void OnEnter(SceneContext& ctx) override;
        void OnUpdate(SceneContext& ctx, float dt) override;
        void OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl) override;
        std::wstring StatusText() const override;

    private:
        // 메뉴 항목. 고르는 동작은 아직 없다 — 지금은 Enter가 "새로 시작"과 같다.
        enum class Menu { NewGame, Continue, Settings, Quit, Count };
        Menu m_selected = Menu::NewGame;
    };
}
