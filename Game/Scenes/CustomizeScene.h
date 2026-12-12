// CustomizeScene.h — 플레이어 커스터마이징 씬 (기획안 5.1의 2~3단계: 캐릭터 꾸미기, 닉네임 설정).
//
// 지금은 클래스 구성만 있다: 꾸미는 화면도, 고르는 동작도 없다.
// 앞으로 채울 것: 주인공 미리 보기(뼈대 캐릭터), 부위별 선택, 이름 입력.
//
// 값의 흐름: 들어올 때 세션의 PlayerProfile을 작업본으로 복사 → (편집) → 확정하면 세션에 되쓴다.
// 뒤로 가면 작업본을 버린다.
#pragma once

#include "Scene.h"

namespace witch
{
    class CustomizeScene : public Scene
    {
    public:
        SceneId Id() const override { return SceneId::Customize; }

        void OnEnter(SceneContext& ctx) override;
        void OnUpdate(SceneContext& ctx, float dt) override;
        void OnRender(SceneContext& ctx, ID3D12GraphicsCommandList* cl) override;
        std::wstring StatusText() const override;

    private:
        // 꾸미기 단계. 단계를 오가는 동작은 아직 없다.
        enum class Step { Appearance, Name, Count };

        void Confirm(SceneContext& ctx);   // 작업본을 세션에 쓰고 다음 씬으로

        PlayerProfile m_draft;             // 편집 중인 작업본
        Step          m_step = Step::Appearance;
    };
}
